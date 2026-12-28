// The game's effects in the replay preview (effects.h): the effect files, the effect models and
// their particle keys, the spawns (efSync_Spawn, efAsync_Dispatch, efAlt_Spawn), the hits, and the
// frame step. The fighters' side (their scripts, their specials, their items, the sword trail) is
// in effects_fighters.cpp. Names in the comments are the decomp's: ef/eflib.c, ef/efsync.c,
// ef/efasync.c, ef/efalt.c, ft/ftcoll.c.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "effects.h"
#include "stage_table.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <functional>
#include <initializer_list>

#include "hsd_anim.h"

namespace launcher {

namespace { thread_local std::shared_ptr<MatchShared> t_match; }
MatchShared& match_shared() {
  if (!t_match) t_match = std::make_shared<MatchShared>();
  return *t_match;
}
void EffectWorld::use() const { if (t_match != shared_) t_match = shared_; }
std::vector<StageFloor>& stage_floors() { return match_shared().floors; }

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kHalfPi = 1.57079632679490f;
constexpr int32_t kWindow = 150;   // frames simulated before the one shown when the world is rebuilt
constexpr int kCatchUp = 4, kCatchUpStage = 24;   // seek_live's frames a frame: the match's, the stage's particles alone
constexpr int32_t kStageWindow = 720;   // the same for the stage's own particles alone
constexpr uint32_t JOBJ_HIDDEN = 1u << 4;

float f32_of(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }

// efAsync_DatEntries: each bank's file and its table's symbol (the gaps are Kirby's copies that
// no one loads and the unused slots).
struct EffectFileName { const char* file; const char* table; };
const EffectFileName kEffectFiles[51] = {
    {"EfCoData.dat", "effCommonDataTable"}, {"EfMrData.dat", "effMarioDataTable"}, {"EfSsData.dat", "effSamusDataTable"},
    {"EfFxData.dat", "effFoxDataTable"}, {"EfCaData.dat", "effCaptainDataTable"}, {"EfKbData.dat", "effKirbyDataTable"},
    {"EfLkData.dat", "effLinkDataTable"}, {"EfPkData.dat", "effPikachuDataTable"}, {"EfDkData.dat", "effDonkeyDataTable"},
    {"EfYsData.dat", "effYoshiDataTable"}, {"EfNsData.dat", "effNessDataTable"}, {"EfPrData.dat", "effPurinDataTable"},
    {"EfKpData.dat", "effKoopaDataTable"}, {"EfMtData.dat", "effMewtwoDataTable"}, {"EfIcData.dat", "effIceclimberDataTable"},
    {"EfPeData.dat", "effPeachDataTable"}, {"EfMsData.dat", "effMarsDataTable"}, {"EfZdData.dat", "effZeldaDataTable"},
    {"EfLgData.dat", "effLuigiDataTable"}, {"EfGnData.dat", "effGanonDataTable"}, {"EfKbMs.dat", "effKirbyMarsDataTable"},
    {"EfKbZd.dat", "effKirbyZeldaDataTable"}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
    {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
    {"EfMnData.dat", "effMenuDataTable"}, {"EfKbMr.dat", "effKirbyMarioDataTable"}, {"EfKbFx.dat", "effKirbyFoxDataTable"},
    {"EfKbSs.dat", "effKirbySamusDataTable"}, {nullptr, nullptr}, {"EfKbPk.dat", "effKirbyPikachuDataTable"},
    {"EfKbLg.dat", "effKirbyLuigiDataTable"}, {"EfKbCa.dat", "effKirbyCaptainDataTable"}, {"EfKbDk.dat", "effKirbyDonkeyDataTable"},
    {nullptr, nullptr}, {"EfKbKp.dat", "effKirbyKoopaDataTable"}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
    {nullptr, nullptr}, {"EfKbIc.dat", "effKirbyIceDataTable"}, {"EfKbGn.dat", "effKirbyGanonDataTable"},
    {"EfKbFe.dat", "effKirbyEmblemDataTable"}, {"EfFeData.dat", "effEmblemDataTable"}, {nullptr, nullptr},
};
// ftData_UnkBytePerCharacter: the effect file each character (internal kind) loads, -1 none.
const int8_t kKindEffectFile[33] = {1, 3, 4, 8, 5, 12, 6, 17, 10, 15, 14, 14, 7, 2, 9, 11, 13,
                                    18, 16, 17, 6, 1, 3, 7, -1, 19, 49, -1, -1, -1, -1, 12, -1};

// The keys of a particle track (HSD_A_J_PTCL, type 40): each key's frame and value (the value's
// bits: the bank in the low 6, the generator id above), read as fobj.c reads a track.
void ptcl_keys(const uint8_t* b, uint32_t length, float start, uint8_t frac, std::vector<std::pair<float, uint32_t>>& out) {
  uint32_t p = 0;
  float t = -start;   // (HSD_FObjReqAnim: the track's own time begins at `start`, so one of -66 has its first key at frame 66)
  auto value = [&](uint32_t* bits) -> bool {
    if (frac == 0) {   // a float as it is (little-endian in the track data)
      if (p + 4 > length) return false;
      *bits = (uint32_t)b[p] | (uint32_t)b[p + 1] << 8 | (uint32_t)b[p + 2] << 16 | (uint32_t)b[p + 3] << 24;
      p += 4;
      return true;
    }
    // A fixed-point value: its number's float bits (the union's integer view of it).
    const float denom = (float)(1u << (frac & 0x1F));
    float v = 0;
    switch (frac & 0xE0) {
      case 0x20: if (p + 2 > length) return false; v = (float)(int16_t)(b[p] | b[p + 1] << 8); p += 2; break;
      case 0x40: if (p + 2 > length) return false; v = (float)(uint16_t)(b[p] | b[p + 1] << 8); p += 2; break;
      case 0x60: if (p + 1 > length) return false; v = (float)(int8_t)b[p]; p += 1; break;
      case 0x80: if (p + 1 > length) return false; v = (float)b[p]; p += 1; break;
      default: return false;
    }
    v /= denom;
    std::memcpy(bits, &v, 4);
    return true;
  };
  for (int guard = 0; guard < 256 && p < length; ++guard) {
    const uint8_t head = b[p++];
    const int op = head & 0xF;
    uint32_t packs = ((head >> 4) & 7) + 1;
    if (head & 0x80) {
      int shift = 3;
      for (uint8_t d = 0x80; (d & 0x80) && p < length;) { d = b[p++]; packs += (uint32_t)(d & 0x7F) << shift; shift += 7; }
    }
    for (uint32_t k = 0; k < packs && p < length; ++k) {
      uint32_t bits = 0;
      if (op == 6) { if (!value(&bits)) return; out.emplace_back(t, bits); }
      else return;   // a particle track is keys only
      // The wait to the next key.
      uint32_t wait = 0;
      int shift = 0;
      for (uint8_t d = 0x80; (d & 0x80) && p < length;) { d = b[p++]; wait |= (uint32_t)(d & 0x7F) << shift; shift += 7; }
      t += (float)wait;
    }
  }
}
}  // namespace

// ---------------------------------------------------------------- loading

bool EffectWorld::load_file(Canvas& canvas, const FighterFiles& files, int bank) {
  if (bank < 0 || bank >= 51 || bank >= ParticleSystem::kBanks || !kEffectFiles[bank].file) return false;
  if (files_[bank]) return files_[bank]->ok;
  files_[bank] = std::make_unique<File>();
  File& f = *files_[bank];
  std::vector<uint8_t> bytes;
  if (!files.disc_file || !files.disc_file(kEffectFiles[bank].file, bytes) || !f.archive.load(std::move(bytes))) return false;
  uint32_t table = 0;
  if (!f.archive.root(kEffectFiles[bank].table, &table)) return false;
  f.base = canvas.upload_raw(f.archive.bytes(0, f.archive.size()), f.archive.size());
  if (!f.base) return false;
  // efAsync_OnLoad: the banks, when the table has them.
  uint32_t cmd = 0, tex = 0;
  const bool has_cmd = f.archive.pointer(table, &cmd), has_tex = f.archive.pointer(table + 4, &tex);
  if (has_cmd && has_tex) {
    if (!f.bank.load(f.archive, table, f.base)) f.bank = ParticleBank{};
    else ps_.set_bank(bank, &f.bank);
  }
  // The effect models (the table's descs from +8: a lifetime and a model with its animations).
  // Their count is only implied: up to the first thing any of them (or the table) points at.
  uint32_t end = table + 8 + 0x14 * 1000;
  auto limit = [&](uint32_t p) { if (p > table && p < end) end = p; };
  if (has_cmd) limit(cmd);
  if (has_tex) limit(tex);
  for (uint32_t at = table + 8; at + 0x14 <= end && at + 0x14 <= f.archive.size(); at += 0x14) {
    Desc d;
    uint32_t w = 0;
    f.archive.u32(at, &w);
    d.lifetime = f32_of(w);
    f.archive.pointer(at + 4, &d.joint);
    f.archive.pointer(at + 8, &d.anim);
    f.archive.pointer(at + 12, &d.matanim);
    for (uint32_t p : {d.joint, d.anim, d.matanim}) limit(p);
    uint32_t shape = 0;
    if (f.archive.pointer(at + 16, &shape)) limit(shape);
    if (at + 0x14 > end) break;
    f.descs.push_back(std::move(d));
  }
  // Their models, read now (the archive is in guest memory already: a model only reads its tree).
  for (Desc& d : f.descs) {
    if (d.joint) {
      auto m = std::make_unique<HsdModel>();
      if (m->load_at(canvas, f.archive, d.joint, f.base)) d.model = std::move(m);
      // efLib_Create: a lifetime with a tenth (x.1) marks a model drawn over whatever is there (the shield, the
      // Reflector): every material of it takes the "depth test: always" flag.
      if (d.model && (uint32_t)(10.0f * d.lifetime) % 10 != 0) d.model->draw_over_all();
    }
    if (d.model && d.anim) read_keys(f, d);
  }
  f.ok = true;
  return true;
}

bool EffectWorld::load(Canvas& canvas, const FighterFiles& files, const std::vector<int>& kinds) {
  // Nothing of an earlier load stays (its guest memory may have been handed back).
  disc_ = files;
  common_items_.clear();
  articles_.clear();
  stage_archive_ = nullptr;
  stage_base_ = 0;
  item_archive_.reset();
  live_.clear();
  hits_.clear();
  tracks_.clear();
  items_.clear();
  frames_ = nullptr;
  lookup_ = nullptr;
  ps_.reset();
  for (int b = 0; b < ParticleSystem::kBanks; ++b) { ps_.set_bank(b, nullptr); files_[b].reset(); }
  frame_ = INT32_MIN;
  stage_ = -1;
  if (!load_file(canvas, files, 0)) { files_[0].reset(); return false; }
  for (int kind : kinds)
    if (kind >= 0 && kind < 33 && kKindEffectFile[kind] >= 0) load_file(canvas, files, kKindEffectFile[kind]);
  // ftCommonData (PlCo.dat's ftLoadCommonData, its first entry): the hit spark settings.
  std::vector<uint8_t> bytes;
  common_ = Archive{};
  Archive& common = common_;
  uint32_t root = 0, data = 0, w = 0;
  if (files.disc_file("PlCo.dat", bytes) && common.load(std::move(bytes)) && common.root_at(0, &root) && common.pointer(root, &data)) {
    if (common.u32(data + 0x3F0, &w)) { const float v = f32_of(w); if (v > 0 && v < 10000) ftcommon_kb_limit_ = v; }
    if (common.u32(data + 0x3F4, &w) && w > 0 && w < 1000) ftcommon_spark_odds_ = (int)w;
    if (common.u32(data + 0x564, &w)) { const float v = f32_of(w); if (v >= 0 && v < 1000) ftcommon_fall_ = v; }
    auto get = [&](uint32_t at, float& out, float lo, float hi) { if (common.u32(data + at, &w)) { const float v = f32_of(w); if (v >= lo && v <= hi) out = v; } };
    get(0x10, trigger_deadzone_, 0.0f, 0.99f);
    get(0x1E8, ftcommon_bounce_, 0.0f, 1.6f);
    get(0x1F0, sound_fall_[0], 0.0f, 1e6f);
    get(0x1F4, sound_fall_[1], 0.0f, 1e6f);
    get(0x208, sound_hurt_[0], 0.0f, 1e6f);
    get(0x20C, sound_hurt_[1], 0.0f, 1e6f);
    float hold = 0;
    get(0x7C8, hold, 1.0f, 1000.0f);
    if (hold > 0) sound_hold_ = (int)std::ceil(hold);
    uint32_t crowd = 0;
    if (common.pointer(root + 4 * 21, &crowd))   // CrowdConfig
      for (uint32_t k = 0; k < 17; ++k)
        if (common.u32(crowd + 4 * k, &w)) crowd_set_[k] = k == 7 || k == 8 || k == 9 || k == 10 || k == 15 ? (float)(int32_t)w : f32_of(w);
    for (uint32_t k = 0; k < 5; ++k) get(0x568 + 4 * k, smoke_speed_[k], 0.0f, 1000.0f);
    for (uint32_t k = 0; k < 4; ++k) if (common.u32(data + 0x57C + 4 * k, &w) && w < 1000) smoke_wait_[k] = (int)w;
    get(0x260, shield_full_, 1.0f, 1000.0f);
    get(0x264, shield_min_, 0.0f, 1.0f);
    get(0x2D4, shield_hard_, 0.0f, 10.0f);
    get(0x2D8, shield_light_, 0.0f, 10.0f);
    get(0x2F4, shield_alpha_, 0.0f, 255.0f);
    uint32_t colors = 0;
    if (common.pointer(root + 0x48, &colors))
      if (const uint8_t* b = common.bytes(colors, 16))
        for (int i = 0; i < 4; ++i) for (int k = 0; k < 3; ++k) shield_colors_[i][k] = b[4 * i + k];
  }
  load_colanims(files);
  load_platforms(canvas);
  return true;
}

bool EffectWorld::load_stage(Canvas& canvas, const Archive& archive, uint32_t base, int stage, float scale,
                             const std::vector<int>& use_groups) {
  stage_archive_ = &archive;
  stage_base_ = base;
  stage_ = -1;
  stage_scale_ = scale > 0.01f && scale < 100.0f ? scale : 1.0f;
  // What each collision line is made of (coll_data +8, 0x10 each: the low byte of its flags at +0xE).
  floor_material_.clear();
  ground_kind_ = -1;
  uint32_t coll = 0, lines = 0, line_count = 0;
  if (archive.root("coll_data", &coll) && archive.pointer(coll + 8, &lines) && archive.u32(coll + 0xC, &line_count) && line_count <= 4096)
    for (uint32_t i = 0; i < line_count; ++i) { const uint8_t* b = archive.bytes(lines + 0x10u * i + 0xE, 2); floor_material_.push_back(b ? b[1] : 0); }
  uint32_t gr = 0;
  if (stage >= 0 && dol_word(kStageIdTable + 12u * (uint32_t)stage, &gr) && gr < 0x47) ground_kind_ = (int)gr;
  static constexpr int kBank = 30;
  if (!loaded() || !base || !archive.size()) return false;
  files_[kBank] = std::make_unique<File>();
  File& f = *files_[kBank];
  uint32_t cmd = 0, tex = 0;
  f.archive = archive;
  if (!f.archive.root("map_ptcl", &cmd) || !f.archive.root("map_texg", &tex)) {
    files_[kBank].reset();
    return false;
  }
  f.base = base;
  if (!f.bank.load_banks(f.archive, cmd, tex, f.base)) { files_[kBank].reset(); return false; }
  ps_.set_bank(kBank, &f.bank);
  f.ok = true;
  stage_ = stage;
  // The model groups the stage creates (map_head +8, 0x34 bytes each: joint, anim joint list, ...)
  // whose animations carry the stage bank's particle keys.
  emitters_.clear();
  uint32_t head = 0, groups = 0, count = 0;
  if (f.archive.root("map_head", &head) && f.archive.pointer(head + 8, &groups) && f.archive.u32(head + 0x0C, &count) && count < 256) {
    for (int gi : use_groups) {
      if (gi < 0 || (uint32_t)gi >= count) continue;
      const uint32_t at = groups + 0x34u * (uint32_t)gi;
      uint32_t joint = 0, list = 0, anim = 0;
      if (!f.archive.pointer(at, &joint) || !f.archive.pointer(at + 4, &list) || !f.archive.pointer(list, &anim)) continue;
      StageEmitter e;
      e.model = std::make_unique<HsdModel>();
      if (!e.model->load_at(canvas, f.archive, joint, f.base)) continue;
      e.anim = anim;
      e.group = gi;
      read_ptcl_keys(f.archive, anim, e.model->joints(), e.keys);
      e.keys.erase(std::remove_if(e.keys.begin(), e.keys.end(), [](const PtclKey& k) { return k.bank != kBank; }), e.keys.end());
      if (e.keys.empty()) continue;
      e.refs.resize(e.model->joints().size());
      emitters_.push_back(std::move(e));
    }
  }
  return true;
}

void EffectWorld::set_stage_runs(Canvas& canvas, const std::vector<StageModel::EmitterRun>& runs) {
  static constexpr int kBank = 30;
  if (!files_[kBank] || !files_[kBank]->ok) return;
  File& f = *files_[kBank];
  uint32_t head = 0, groups = 0, count = 0, joint = 0;
  if (!f.archive.root("map_head", &head) || !f.archive.pointer(head + 8, &groups) || !f.archive.u32(head + 0x0C, &count)) return;
  std::vector<uint32_t> none;   // the animations without keys
  for (const StageModel::EmitterRun& r : runs) {
    if (r.effect) {   // started by the stage's code: the same one again later is one more run of it
      bool again = false;
      for (StageEmitter& e : emitters_) if (!again && e.timed && e.code.effect == r.effect && e.group == r.group && e.joint == r.joint && e.code.how == r.how) { e.runs.push_back({r.from, r.until}); again = true; }
      if (again) continue;
      StageEmitter e;
      e.archive = r.archive ? r.archive : &f.archive;
      e.model = std::make_unique<HsdModel>();
      uint32_t at = r.model;
      const bool posed = r.how == StageModel::EmitterRun::AtJoint || r.how == StageModel::EmitterRun::OnJoint || r.how == StageModel::EmitterRun::Puffs;
      if (posed && !at && (r.group < 0 || (uint32_t)r.group >= count || !f.archive.pointer(groups + 0x34u * (uint32_t)r.group, &at))) continue;
      if (posed && (!e.model->load_at(canvas, *e.archive, at, f.base) || (size_t)r.joint >= e.model->joints().size())) continue;
      e.anim = posed ? r.anim : 0; e.group = r.group; e.joint = r.joint; e.loop = r.loop; e.timed = true; e.code = r;
      e.refs.resize(e.model->joints().size());
      e.runs.push_back({r.from, r.until});
      emitters_.push_back(std::move(e));
      continue;
    }
    bool known = std::find(none.begin(), none.end(), r.anim) != none.end();
    for (StageEmitter& e : emitters_)
      if (e.timed && !e.code.effect && e.group == r.group && e.anim == r.anim && e.alone == r.alone && e.code.id == r.id && e.archive == (r.archive ? r.archive : &f.archive)) { e.runs.push_back({r.from, r.until}); known = true; break; }
    if (known) continue;
    if (r.archive) joint = r.model;
    else if (r.group < 0 || (uint32_t)r.group >= count || !f.archive.pointer(groups + 0x34u * (uint32_t)r.group, &joint)) continue;
    StageEmitter e;
    e.archive = r.archive ? r.archive : &f.archive;
    e.code.ends = r.ends; e.code.put = r.put; e.code.id = r.id;
    e.model = std::make_unique<HsdModel>();
    if (!e.model->load_at(canvas, *e.archive, joint, f.base) || (size_t)r.joint >= e.model->joints().size()) continue;
    e.anim = r.anim; e.group = r.group; e.joint = r.joint; e.alone = r.alone; e.loop = r.loop; e.timed = true;
    read_ptcl_keys(*e.archive, r.anim, e.model->joints(), e.keys, r.joint, r.alone);
    e.keys.erase(std::remove_if(e.keys.begin(), e.keys.end(), [](const PtclKey& k) { return k.bank != kBank; }), e.keys.end());
    if (e.keys.empty()) { none.push_back(r.anim); continue; }
    e.refs.resize(e.model->joints().size());
    e.runs.push_back({r.from, r.until});
    emitters_.push_back(std::move(e));
  }
  frame_ = INT32_MIN;
}

void EffectWorld::renew_stage_runs(Canvas& canvas, const std::vector<StageModel::EmitterRun>& runs) {
  for (StageEmitter& e : emitters_) if (e.timed) e.runs.clear();
  const int32_t at = frame_;
  set_stage_runs(canvas, runs);
  frame_ = at;
}

// The edge of Pokemon Stadium's field (grpstadium.c lbl_803E1630): its corners and the length to the next.
static constexpr struct { float at[3], length; } kFieldEdge[] = {
    {{-50, 5, 50}, 100}, {{50, 5, 50}, 28.28f}, {{70, 5, 30}, 53.85f}, {{70, 5, -30}, 5}, {{50, 5, -50}, 100},
    {{-50, 5, -50}, 28.28f}, {{-70, 5, -30}, 60}, {{-70, 5, 30}, 28.28f}, {{-50, 5, 50}, 0},
};

// An effect the stage's own code starts, at `frame` of a run that began at `made` (its joints posed). One that goes on
// for good is also started late: a match seen from the middle has it.
void EffectWorld::start_code_effect(StageEmitter& e, int32_t frame, int32_t made) {
  using R = StageModel::EmitterRun;
  auto at_place = [&](const float* at) -> ParticleSystem::Generator* {   // grLib_801C96F8
    ParticleSystem::Generator* g = ps_.generator(0, e.code.effect / 1000, e.code.effect);
    if (!g) return nullptr;
    ParticleSystem::AppSrt* s = g->appsrt ? g->appsrt : ps_.add_appsrt(g, 1);
    if (!s) { ps_.kill(g); return nullptr; }
    s->xA2 = 0;
    for (int k = 0; k < 3; ++k) { s->translate[k] = at[k]; s->scale[k] *= stage_scale_; g->pos[k] = 0.0f; }
    return g;
  };
  auto ref = [&]() -> PsJointRef& {
    PsJointRef& j = e.refs[(size_t)e.joint];
    if (!j) j = std::make_shared<PsJoint>();
    j->mtx = e.model->joints()[(size_t)e.joint].world;
    return j;
  };
  if (e.code.how == R::Around) {
    float all = 0;
    for (const auto& c : kFieldEdge) all += c.length;
    for (int n = 0; n < 5; ++n) {
      float along = all * ps_.randf();
      size_t i = 0;
      while (i < 7 && along > kFieldEdge[i].length) along -= kFieldEdge[i++].length;
      float at[3];
      for (int k = 0; k < 3; ++k) at[k] = (kFieldEdge[i].at[k] + (kFieldEdge[i + 1].at[k] - kFieldEdge[i].at[k]) * (along / kFieldEdge[i].length)) * stage_scale_;
      at_place(at);
    }
    return;
  }
  if (e.code.how == R::Puffs) {
    // The game rolls 10 to 29 each time; here the rolls are the run's own, so a frame looks the same however it was reached.
    while (e.puffs.empty() || e.puffs.back() < frame - made) {
      const uint32_t h = (uint32_t)(e.puffs.size() + 1) * 2654435761u;
      e.puffs.push_back(e.puffs.empty() ? 1 : e.puffs.back() + 12 + (int32_t)((h >> 16) % 20u));
    }
    if (std::binary_search(e.puffs.begin(), e.puffs.end(), frame - made)) ps_.generator_once(0, e.code.effect / 1000, e.code.effect, ref());
    return;
  }
  if (e.started == made) return;
  ParticleSystem::Generator* g = nullptr;
  if (e.code.how == R::AtPlace) g = at_place(e.code.place);
  else if (e.code.how == R::OnJoint) g = ps_.generator_attached(0, e.code.effect / 1000, e.code.effect, ref());
  else {
    const Mtx34& w = e.model->joints()[(size_t)e.joint].world;
    const float at[3] = {w.m[0][3], w.m[1][3], w.m[2][3]};
    g = at_place(at);
  }
  e.started = made;
  if (g && frame > std::max(made, first_) && g->gen_life) { ps_.kill(g); g = nullptr; }   // one that is over by now
  e.gen = g ? g->idnum : 0;
}

// The stage's particle keys at `frame` (its animations run from the replay's first frame, looping):
// the joints posed (scaled under the stage's scaling joint, as StageModel::update), the joints the
// generators hang on moved with them, the keys passed on the way fired.
void EffectWorld::step_emitters(int32_t frame) {
  if (emitters_.empty() || !files_[30] || !files_[30]->ok) return;
  // The stage's animations start a frame before the replay's first frame, and loop (grLib's)
  // whatever their own flag says: Battlefield's keys at frame 0 fire again on the replay's frames
  // 276, 676, 1076... (state logs: every Battlefield match).
  for (StageEmitter& e : emitters_) {
    // When its group was made (the frame before the replay's first, at the start), and whether it
    // is there: Battlefield's backgrounds come and go (BgChange).
    int32_t made = first_ - 1;
    bool there = true;
    if (stage_ == 31 && (e.group == 1 || e.group == 2 || e.group == 4)) {
      there = e.group == 1;
      for (const BgChange& c : bg_changes_) {
        if (frame < c.pick || c.next == c.prev) break;
        if (c.next == e.group) { there = true; made = c.pick; }
        else if (c.prev == e.group) there = frame < c.remove;
      }
    }
    if (e.timed) {
      there = false;
      for (const auto& r : e.runs) if (frame >= r.first && frame < r.second) { there = true; made = r.first; }
    }
    if (!there) {
      if (e.code.effect && e.started != INT32_MIN) {   // its time is over
        if (e.gen) {
          if (e.code.clear) ps_.clear_id(e.gen);
          ps_.kill_id(e.gen);
        }
        e.started = INT32_MIN; e.gen = 0;
      }
      if (e.code.ends && !e.code.effect) for (PsJointRef& j : e.refs) if (j) { ps_.kill_on(j.get()); j.reset(); }
      continue;
    }
    const Archive& a = e.archive ? *e.archive : files_[30]->archive;
    if (e.code.effect && e.model->joints().empty()) { start_code_effect(e, frame, made); continue; }
    const float to = (float)(frame - made), from = to - 1.0f;
    HsdModel& m = *e.model;
    m.reset_pose();
    if (e.code.effect) { if (e.anim) apply_anim_joint(a, e.anim, std::max(0.0f, to), m, e.loop); }
    else apply_anim_joint(a, e.anim, std::max(0.0f, to), m, e.loop, (size_t)e.joint, e.joint == 0, !e.alone);
    auto& pose = m.pose();
    const auto& joints = m.joints();
    for (size_t j = 0; j < pose.size() && j < joints.size() && !e.code.put; ++j) {
      if (joints[j].parent >= 0) continue;
      for (int k = 0; k < 3; ++k) { pose[j].pos[k] *= stage_scale_; pose[j].scale[k] *= stage_scale_; }
    }
    if (e.code.put) e.code.put(m, frame); else m.compute();
    if (e.code.effect) start_code_effect(e, frame, made);
    for (const PtclKey& k : e.keys) {
      bool fire;
      if (frame == first_ || frame == made) fire = k.frame <= to;   // everything up to its time on its first frame
      else if (k.end > 0.0f && to >= k.end) {   // from the end of its first time through
        const float x = std::fmod(from, k.end), y = std::fmod(to, k.end);
        fire = x <= y ? (k.frame > x && k.frame <= y) : (k.frame > x || k.frame <= y);
      } else fire = k.frame > from && k.frame <= to;
      if (!e.loop && k.end > 0.0f && from >= k.end) fire = false;   // once through
      if (!fire || k.joint < 0 || (size_t)k.joint >= e.refs.size()) continue;
      if (!e.refs[(size_t)k.joint]) e.refs[(size_t)k.joint] = std::make_shared<PsJoint>();
      ps_.generator_attached(0, k.id / 1000, k.id, e.refs[(size_t)k.joint]);
    }
    for (size_t j = 0; j < e.refs.size(); ++j)
      if (e.refs[j]) e.refs[j]->mtx = joints[j].world;
  }
}

// What the stage makes each frame. Pokemon Stadium's display (grStadium_801D1390 ->
// grStadium_801D1E20): one chance in 200 a frame of a firework, generator 0x7530 of the stage's
// bank, at (+-(100..299), -100, -660) x the stage's size, set by a transform of its own (grLib_801C96F8).
// The game draws its chance from HSD_Randi, whose place in a frame's draws the replay does not
// keep; this draws it from the frame number instead, so they come as often but not at the same times.
void EffectWorld::step_stage(int32_t frame) {
  step_emitters(frame);
  if (stage_ != 3) return;
  uint32_t h = (uint32_t)frame * 2654435761u ^ 0x5F3759DFu;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  if (h % 200u != 0) return;
  const int a = (int)((h >> 8) & 1), b = (int)((h >> 9) % 200u);
  float pos[3] = {(float)((a * 2 - 1) * (b + 100)), -100.0f, -660.0f};
  for (float& v : pos) v *= stage_scale_;
  ParticleSystem::Generator* g = ps_.generator(0, 30, 0x7530);
  if (!g) return;
  ParticleSystem::AppSrt* srt = g->appsrt ? g->appsrt : ps_.add_appsrt(g, 1);
  if (!srt) { ps_.kill(g); return; }
  srt->xA2 = 0;
  for (int k = 0; k < 3; ++k) { srt->translate[k] = pos[k]; srt->scale[k] *= stage_scale_; g->pos[k] = 0.0f; }
}

// The particle keys of a model's animation, by joint (the animation's tree beside the joints).
void EffectWorld::read_keys(File& f, Desc& d) { read_ptcl_keys(f.archive, d.anim, d.model->joints(), d.keys); }

void EffectWorld::read_ptcl_keys(const Archive& a, uint32_t anim, const std::vector<HsdModel::Joint>& joints, std::vector<PtclKey>& out,
                                 int first_joint, bool alone) {
  size_t index_j = (size_t)first_joint;
  bool top = true;   // from one joint: not the ones beside it
  std::function<void(uint32_t)> walk = [&](uint32_t aj) {
    const bool only = top && first_joint > 0;
    top = false;
    for (int guard = 0; guard < 1024 && index_j < joints.size(); ++guard) {
      const int j = (int)index_j++;
      uint32_t aobj = 0, fobj = 0;
      if (a.pointer(aj + 8, &aobj)) {
        uint32_t aflags = 0, aend = 0;
        a.u32(aobj, &aflags);
        a.u32(aobj + 4, &aend);
        const bool loops = (aflags & 0x20000000u) != 0 && f32_of(aend) > 0;
        for (bool more = a.pointer(aobj + 8, &fobj); more; more = a.pointer(fobj, &fobj)) {
          uint32_t length = 0, data = 0, start = 0;
          a.u32(fobj + 4, &length);
          a.u32(fobj + 8, &start);
          const uint8_t* h = a.bytes(fobj + 0x0C, 3);
          if (!h || h[0] != 40 || !a.pointer(fobj + 0x10, &data)) continue;
          const uint8_t* b = a.bytes(data, length);
          if (!b) continue;
          std::vector<std::pair<float, uint32_t>> keys;
          ptcl_keys(b, length, f32_of(start), h[1], keys);
          for (const auto& k : keys) out.push_back({j, k.first, (int)(k.second & 0x3F), (int)((k.second >> 6) & 0xFFFFFF), f32_of(aend), loops});
        }
      }
      uint32_t child = 0, next = 0;
      if (alone) break;
      if (a.pointer(aj, &child)) walk(child);
      else {
        // No animation below: skip the joint's subtree.
        while (index_j < joints.size()) {
          int p = joints[index_j].parent;
          while (p >= 0 && p != j) p = joints[(size_t)p].parent;
          if (p != j) break;
          ++index_j;
        }
      }
      if (only) break;
      if (!a.pointer(aj + 4, &next)) break;
      aj = next;
    }
  };
  walk(anim);
}

EffectWorld::Desc* EffectWorld::desc(int gfx) {
  File* f = file(gfx / 1000);
  const int i = gfx % 1000;
  if (!f || !f->ok || i < 0 || (size_t)i >= f->descs.size()) return nullptr;
  Desc& d = f->descs[(size_t)i];
  return d.model ? &d : nullptr;
}

// ---------------------------------------------------------------- effect models

// efLib_Create: a model effect; its animation runs at frame 0 once the caller has set it up
// (efSync_Spawn's animation queue, flushed after the spawn): `start` below.
EffectWorld::Instance* EffectWorld::create(int gfx, const float pos[3]) {
  Desc* d = desc(gfx);
  if (!d) return nullptr;
  Instance in;
  in.gfx = gfx;
  if (pos) std::memcpy(in.pos, pos, sizeof in.pos);
  in.lifetime = (uint16_t)(uint32_t)d->lifetime;
  if (in.lifetime) ++in.lifetime;
  live_.push_back(std::move(in));
  return &live_.back();
}

void EffectWorld::pose(Instance& in) {
  Desc* d = desc(in.gfx);
  if (!d) return;
  File& f = *file(in.gfx / 1000);
  HsdModel& m = *d->model;
  m.reset_pose();
  for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
  auto& top = m.pose()[0];
  std::memcpy(top.pos, in.pos, sizeof top.pos);
  Track* parent = in.parent >= 0 && (size_t)in.parent < tracks_.size() ? &tracks_[(size_t)in.parent] : nullptr;
  if (in.update == Update::Shield && parent && parent->present && in.attach >= 0) {
    // EF_SCALE_INHERIT: the shield joint's world scale, the joint itself scaled to the shield's
    // size (ftCo_80091D58) in place of what its animation has.
    Mtx34 bone;
    FighterModel* fm = posed(*parent);
    if (fm && joint_world(*parent, in.attach, bone)) {
      const float ws = std::sqrt(bone.m[0][1] * bone.m[0][1] + bone.m[1][1] * bone.m[1][1] + bone.m[2][1] * bone.m[2][1]);
      const auto& fpose = fm->model().pose();
      const float own = (size_t)in.attach < fpose.size() && std::fabs(fpose[(size_t)in.attach].scale[1]) > 1e-6f ? fpose[(size_t)in.attach].scale[1] : 1.0f;
      in.has_scale = true;
      in.scale = ws / own * shield_size(*parent, *fm);
    }
  }
  if (in.has_scale) top.scale[0] = top.scale[1] = top.scale[2] = in.scale;
  if (in.rot_z != 0) top.rot[2] = in.rot_z;
  if (in.rot_x != 0) top.rot[0] = in.rot_x;
  if (in.has_rot_y) top.rot[1] = in.rot_y;
  if (d->anim) apply_anim_joint(f.archive, d->anim, in.time, m, false);
  // What efLib_Update runs after the animation (EF_Effect::update).
  const float facing = parent ? parent->now.facing : 1.0f;
  switch (in.update) {
    case Update::RotYFromDir:   // efLib_Cb_SetRotY_FromFighterDir
      top.rot[1] = facing < 0 ? -kHalfPi : kHalfPi;
      break;
    case Update::RotYZFromFighter: {   // efLib_Cb_SetRotYZ_FromFighter: Fire Fox along its flight
      const float a = kHalfPi - (parent ? parent->fire_angle : 0.0f);
      if (facing < 0) { top.rot[1] = -kHalfPi; top.rot[2] = a; }
      else { top.rot[1] = kHalfPi; top.rot[2] = -a; }
      break;
    }
    case Update::ScaleFromParam:   // efLib_Cb_SetScale_FromParamX
      for (float& s : top.scale) s *= in.param;
      break;
    case Update::RotYZFromParamDir:
      top.rot[1] = facing < 0 ? -kHalfPi : kHalfPi;
      top.rot[2] = facing < 0 ? in.param : -in.param;
      break;
    case Update::ScaleRotYFromFighter: {   // efLib_Cb_SetScaleRotY_FromFighter: the Screw Attack
      FighterModel* fm = parent ? model_of(*parent) : nullptr;
      const float s = fm ? fm->scale() : 1.0f;
      for (float& v : top.scale) v *= s;
      top.rot[1] = facing < 0 ? -kHalfPi : kHalfPi;
      break;
    }
    case Update::Tornado:    // efLib_Cb_ftMr_SpecialLw, efLib_Cb_ftLg_SpecialLw: its dust, on the ground
    case Update::Fortress: { // efLib_Cb_ftKp_SpecialHi: the second model, on the ground
      if (parent && parent->now.action == in.shown_in) break;
      int from = in.update == Update::Fortress ? 0 : -1;   // the Tornado's: its root's second child
      for (size_t j = 1, n = 0; from < 0 && j < m.joints().size(); ++j) if (m.joints()[j].parent == 0 && ++n == 2) from = (int)j;
      if (from < 0) break;
      for (size_t j = (size_t)from; j < m.joints().size(); ++j) {
        int p = (int)j;
        while (p >= 0 && p != from) p = m.joints()[(size_t)p].parent;
        if (p == from) m.joints()[j].hidden = true;
      }
      break;
    }
    case Update::Cutter:     // efLib_Cb_SetRotYAndTransition
      if (in.param != 0) top.rot[1] = facing < 0 ? -kHalfPi : kHalfPi;
      break;
    case Update::JointZ:     // efLib_Cb_SetJObjOffsetZ: its child 2 further each frame
      if (m.pose().size() > 1) m.pose()[1].pos[2] = -6.0f + 2.0f * in.time;
      break;
    case Update::None: case Update::Shield: case Update::Thrown: case Update::Screw: break;
  }
  // Following a fighter's joint (the RObj constraints: its position, and with AttachChild its
  // orientation, the effect's own scale kept).
  Mtx34 bone;
  bool follows = in.attach >= 0 && parent && joint_world(*parent, in.attach, bone);
  if (in.item) {   // on an item: the joint it is held by
    const replay::ItemFrame* it = item_on(frame_, in.item - 1);
    HsdModel* im = it ? pose_article(*it) : nullptr;
    if (im) {
      const int j = std::clamp(articles_.find(it->kind)->second.held, 0, (int)im->joints().size() - 1);
      bone = im->joints()[(size_t)j].world;
      follows = true;
    }
  }
  if (follows) {
    Mtx34 w = Mtx34::srt(top.scale, top.rot, top.pos);
    if (in.attach_orient) {
      for (int k = 0; k < 3; ++k) {
        float own = 0, other = 0;
        for (int r = 0; r < 3; ++r) { own += w.m[r][k] * w.m[r][k]; other += bone.m[r][k] * bone.m[r][k]; }
        own = std::sqrt(own); other = std::sqrt(other);
        const float s = other > 1e-10f ? own / other : 0.0f;
        for (int r = 0; r < 3; ++r) w.m[r][k] = bone.m[r][k] * s;
      }
    }
    for (int r = 0; r < 3; ++r) w.m[r][3] = bone.m[r][3] + in.off[r];
    for (int k = 0; k < 3; ++k) in.pos[k] = w.m[k][3];   // where it stays if the fighter goes
    m.compute_pinned(Mtx34(), 0, w);
  } else {
    m.compute();
  }
  for (size_t j = 0; j < in.joints.size() && j < m.joints().size(); ++j) {
    if (!in.joints[j]) continue;
    PsJoint& pj = *in.joints[j];
    pj.mtx = m.joints()[j].world;
    std::memcpy(pj.root_rot, m.pose()[0].rot, sizeof pj.root_rot);
    std::memcpy(pj.root_scale, m.pose()[0].scale, sizeof pj.root_scale);
    std::memcpy(pj.root_pos, m.pose()[0].pos, sizeof pj.root_pos);
  }
}

// The particle keys between two frames of its animation (all at `from` too on the first run).
void EffectWorld::fire_keys(Instance& in, float from, float to, bool first) {
  Desc* d = desc(in.gfx);
  if (!d) return;
  for (const PtclKey& k : d->keys) {
    bool fire;
    if (first) fire = k.frame <= to;
    else if (k.loop && to >= k.end) {   // (starting over as it reaches its end: HSD_AObjInterpretAnim)
      // A looping animation passes its keys again each time round (the frame kept within its end).
      const float a = std::fmod(from, k.end), b = std::fmod(to, k.end);
      fire = a <= b ? (k.frame > a && k.frame <= b) : (k.frame > a || k.frame <= b);
    } else fire = k.frame > from && k.frame <= to;
    if (!fire) continue;
    if (k.bank == 0x1E) continue;   // the stage's own (grLib)
    if (in.joints.size() < d->model->joints().size()) in.joints.resize(d->model->joints().size());
    if (!in.joints[(size_t)k.joint]) {
      in.joints[(size_t)k.joint] = std::make_shared<PsJoint>();
      pose(in);
    }
    spawn_particle_effect(k.bank, k.id, in.joints[(size_t)k.joint]);
  }
}

// efLib_SpawnParticleEffect with the dynamic flag (efLib_Cb_DPtcl): the generator a key asks for,
// hung on its joint as the id says.
void EffectWorld::spawn_particle_effect(int bank, int id, const PsJointRef& joint) {
  const PsJointRef j = joint;
  const PsJoint& root = *j;
  auto with_appsrt = [&](int status) -> ParticleSystem::Generator* {   // eflib_create_generator_add_appsrt
    ParticleSystem::Generator* g = ps_.generator_attached(0, id / 1000, id, j);
    if (!g) return nullptr;
    ParticleSystem::AppSrt* s = g->appsrt ? g->appsrt : ps_.add_appsrt(g, status);
    if (!s) { ps_.kill(g); return nullptr; }
    s->gp = g;
    g->type = (uint16_t)((g->type & 0xF9FFu) | 0x800u);
    return g;
  };
  auto standalone = [&](int link, int b) -> ParticleSystem::Generator* {   // efLib_AddGeneratorAppSRT(.., 1)
    ParticleSystem::Generator* g = ps_.generator(link, b, id);
    if (!g) return nullptr;
    if (!g->appsrt && !ps_.add_appsrt(g, 1)) { ps_.kill(g); return nullptr; }
    return g;
  };
  int chk = 0;
  switch (id) {
    case 0x4A38: case 0x4A39: case 0x4A3A: case 0xB798: case 0xB799: case 0xB79A:
      if (auto* g = with_appsrt(0)) g->appsrt->rot[1] = root.root_rot[1];
      return;
    case 0x2D: case 0x2E: case 0x31:
      if (auto* g = with_appsrt(0)) g->type |= 0x1000;
      return;
    case 0x127:
      if (auto* g = with_appsrt(0)) { g->appsrt->rot[1] = root.root_rot[1]; std::memcpy(g->appsrt->scale, root.root_scale, 12); }
      return;
    case 0x2: case 0x6: case 0xA3: case 0xA7: case 0xAA: case 0xF2: case 0x12A: case 0x132: case 0x133:
      if (auto* g = with_appsrt(0)) std::memcpy(g->appsrt->scale, root.root_scale, 12);
      return;
    case 0x16D: case 0x16E: case 0x16F: case 0x170: case 0x7E2:
      if (auto* g = standalone(0, id / 1000)) { g->appsrt->rot[1] = root.root_rot[1]; std::memcpy(g->appsrt->translate, root.root_pos, 12); }
      return;
    case 0xD4:
      if (auto* g = standalone(2, bank)) {
        g->appsrt->rot[2] = root.root_rot[2];
        std::memcpy(g->appsrt->translate, root.root_pos, 12);
        std::memcpy(g->appsrt->scale, root.root_scale, 12);
      }
      return;
    case 0x243:
      if (auto* g = standalone(2, bank)) { g->appsrt->rot[2] = root.root_rot[2]; std::memcpy(g->appsrt->translate, root.root_pos, 12); }
      return;
    case 0xE3:
      if (auto* g = standalone(0, id / 1000)) {
        for (int k = 0; k < 3; ++k) g->appsrt->translate[k] = root.mtx.m[k][3];
        std::memcpy(g->appsrt->scale, root.root_scale, 12);
      }
      return;
    case 0xFC: case 0xFF: case 0xF7: case 0x7918: chk = 1; break;
    default: break;
  }
  ps_.generator_attached(chk, bank, id, j);
}

// efLib_DestroyAll for a fighter: its effects and the generators hung on their joints and on the
// fighter's own (ftCommon_8007DB24 clears x2219_b0 with it).
void EffectWorld::destroy_effects_of(int track) {
  for (size_t i = 0; i < live_.size();) {
    if (live_[i].parent != track) { ++i; continue; }
    for (const PsJointRef& j : live_[i].joints) if (j) ps_.kill_attached(j.get());
    live_.erase(live_.begin() + (std::ptrdiff_t)i);
  }
  if (track >= 0 && (size_t)track < tracks_.size()) {
    Track& t = tracks_[(size_t)track];
    for (auto& r : t.joint_refs) ps_.kill_attached(r.second.get());
    t.has_gfx = false;
  }
}

// ---------------------------------------------------------------- spawns

// efSync_Spawn and what it hands to (efAsync_Dispatch for 0x250..0x477, efAlt_Spawn for
// 0x479..0x4B9, its own cases above): the ids the preview's fighters and hits use. `track` and
// `joint`: the fighter and joint for the spawns that take a joint; `pos` for those that take a
// place; `f1`, `f2`: the floats some take after them. Returns non-null when something was made.
void* EffectWorld::ef_sync(int gfx, int track, int joint, const float* pos, const float* f1, const float* f2, int joint2) {
  if (sounds_on_ && track < 0 && (gfx == 0x40C || gfx == 0x40E)) sound(0x74);   // an item bursting (it_80272A60, it_80272B40)
  made_from_ = live_.size();
  Track* t = track >= 0 && (size_t)track < tracks_.size() ? &tracks_[(size_t)track] : nullptr;
  const float zero[3] = {0, 0, 0};
  float jpos[3] = {0, 0, 0};
  Mtx34 bone;
  const bool have_joint = t && joint >= 0 && joint_world(*t, joint, bone);
  if (have_joint) for (int k = 0; k < 3; ++k) jpos[k] = bone.m[k][3];
  const float* at = pos ? pos : zero;
  const float a1 = f1 ? *f1 : 0.0f, a2 = f2 ? *f2 : 0.0f;
  void* made = nullptr;
  last_made_ = -1;
  auto finish = [&](Instance* in) -> Instance* {
    if (!in) return nullptr;
    in->parent = track;
    made = in;
    last_made_ = (int)(live_.size() - 1);
    return in;
  };
  // ---- the model effects (efLib_Create_*)
  auto at_pos = [&](int id) { return finish(create(id, at)); };   // efLib_Create_Attach_Pos
  auto attach = [&](int id) -> Instance* {                         // efLib_Create_Attach
    if (!have_joint) return nullptr;
    Instance* in = finish(create(id, jpos));
    if (in) in->attach = joint;
    return in;
  };
  auto attach_child = [&](int id) -> Instance* {                   // efLib_Create_AttachChild
    Instance* in = attach(id);
    if (in) in->attach_orient = true;
    return in;
  };
  auto attach_scale = [&](Instance* in) -> Instance* {             // .._Scale: the fighter's size
    if (!in) return nullptr;
    FighterModel* fm = t ? model_of(*t) : nullptr;
    in->has_scale = true;
    in->scale = fm ? fm->scale() : 1.0f;
    return in;
  };
  auto facing = [&](Instance* in, float dir) { if (in) { in->has_rot_y = true; in->rot_y = dir < 0 ? -kHalfPi : kHalfPi; } };
  // ---- generators
  auto gen_at = [&](int gid, const float* p) -> ParticleSystem::Generator* {   // efLib_CreateGenerator
    int link = 0;
    if (gid == 0x121) link = 2;
    else if (gid == 0xFF || gid == 0x7918 || gid == 0xFC || gid == 0xF7) link = 1;
    ParticleSystem::Generator* g = ps_.generator(link, gid / 1000, gid);
    if (g) { std::memcpy(g->pos, p, 12); made = g; }
    return g;
  };
  auto gen_appsrt = [&](int gid) -> ParticleSystem::Generator* {   // efLib_CreateGenerator_AddAppSRT
    ParticleSystem::Generator* g = ps_.generator(0, gid / 1000, gid);
    if (g && !g->appsrt && !ps_.add_appsrt(g, 1)) { ps_.kill(g); return nullptr; }
    if (g) made = g;
    return g;
  };
  auto gen_dir = [&](int gid, const float* p, float dir) {   // efLib_CreateGenerator_Translate_FacingDir
    if (ParticleSystem::Generator* g = gen_appsrt(gid)) {
      std::memcpy(g->appsrt->translate, p, 12);
      if (dir < 0.0f) { g->kind |= 0x40000; g->appsrt->rot[1] = -kHalfPi; }
      else g->appsrt->rot[1] = kHalfPi;
    }
  };
  auto gen_joint = [&](int gid, int bank) -> ParticleSystem::Generator* {   // hsd_8039EFAC on the joint
    if (!have_joint) return nullptr;
    ParticleSystem::Generator* g = ps_.generator_attached(0, bank, gid, joint_ref(track, joint));
    if (g) made = g;
    return g;
  };
  auto gen_joint_appsrt = [&](int gid) -> ParticleSystem::Generator* {   // efLib_CreateGenerator_Attach_AddAppSRT
    ParticleSystem::Generator* g = gen_joint(gid, gid / 1000);
    if (!g) return nullptr;
    ParticleSystem::AppSrt* s = g->appsrt ? g->appsrt : ps_.add_appsrt(g, 0);
    if (!s) { ps_.kill(g); made = nullptr; return nullptr; }
    s->gp = g;
    g->type = (uint16_t)((g->type & 0xF9FFu) | 0x800u);
    return g;
  };
  auto gen_joint_dir = [&](int gid, float dir) {   // efLib_CreateGenerator_AppSRT_SetFacingDir
    if (ParticleSystem::Generator* g = gen_joint_appsrt(gid)) g->appsrt->rot[1] = dir < 0 ? -kHalfPi : kHalfPi;
  };
  auto gen_joint_scale = [&](int gid, float s) {   // efLib_CreateGenerator_AppSRT_SetScale
    if (ParticleSystem::Generator* g = gen_joint_appsrt(gid)) g->appsrt->scale[0] = g->appsrt->scale[1] = g->appsrt->scale[2] = s;
  };
  // On another of the fighter's joints (the ones made of two or three models).
  auto attach_to = [&](int id, int j) -> Instance* {
    Mtx34 w;
    if (!t || j < 0 || !joint_world(*t, j, w)) return nullptr;
    const float p[3] = {w.m[0][3], w.m[1][3], w.m[2][3]};
    Instance* in = finish(create(id, p));
    if (in) in->attach = j;
    return in;
  };
  auto turned = [&](Instance* in) { if (in) in->update = Update::RotYFromDir; return in; };   // .._FacingDir
  auto sized = [&](Instance* in, float s) { if (in) { in->has_scale = true; in->scale = s; } return in; };
  auto own_scale = [&]() { FighterModel* fm = t ? model_of(*t) : nullptr; return fm ? fm->scale() : 1.0f; };
  auto gen_place = [&](int gid, float s, float ry) {   // ..AddAppSRT, put at the place
    if (ParticleSystem::Generator* g = gen_appsrt(gid)) {
      std::memcpy(g->appsrt->translate, at, 12);
      g->appsrt->scale[0] = g->appsrt->scale[1] = g->appsrt->scale[2] = s;
      if (ry != 0) g->appsrt->rot[1] = ry;
    }
  };
  auto gen_joint_place = [&](int gid, float s) {   // the same at the joint, not on it
    if (!have_joint) return;
    if (ParticleSystem::Generator* g = gen_appsrt(gid)) {
      std::memcpy(g->appsrt->translate, jpos, 12);
      g->appsrt->scale[0] = g->appsrt->scale[1] = g->appsrt->scale[2] = s;
    }
  };
  if (gfx < 0x250 || gfx / 1000 == 0x1E) { gen_at(gfx, at); return made; }
  // A coin's sparkle without Mario's file loaded (efSync_Spawn).
  if (gfx == 0x479 && !desc(1000)) gfx = 0x506;
  switch (gfx) {
    // ---- efAsync_Dispatch: the common effects
    case 0x3E8: {   // a hit: the spark sized by the damage
      Instance* in = at_pos(ps_.randi(8) == 0 ? 9 : 10);
      if (in) { in->has_scale = true; in->scale = std::clamp(0.04f * a1 + 0.3f, 0.3f, 1.5f); }
      break;
    }
    case 0x3E9: gen_at(0xC, at); break;
    case 0x3EA: gen_at(0x14, at); break;
    case 0x3EB: at_pos(7); break;
    case 0x3EC: if (Instance* in = at_pos(8)) in->rot_z = 2.0f * kPi * ps_.randf(); break;
    case 0x3ED:
      if (gen_at(0x50, at)) {
        if (ParticleSystem::Generator* g = gen_appsrt(0x54)) {
          std::memcpy(g->appsrt->translate, at, 12);
          g->appsrt->rot[1] = a1 < 0.0f ? 0.0f : -kPi;
        }
      }
      break;
    case 0x3EE: if (Instance* in = at_pos(0x27)) in->rot_z = 2.0f * kPi * ps_.randf(); break;
    case 0x3EF: gen_dir(0x42, at, -a1); break;
    case 0x3F0: gen_dir(0x42, at, a1); break;
    case 0x3F1: gen_dir(0x14B, at, -a1); break;
    case 0x3F2: gen_dir(0x14B, at, a1); break;
    case 0x3F3: gen_at(0xB, at); break;
    case 0x3F4: gen_at(0x48, at); break;
    case 0x3F5: facing(at_pos(0x10), a1); break;
    case 0x3F6: at_pos(0x11); break;
    case 0x3F7: case 0x3F8: case 0x3F9: case 0x3FD: case 0x3FF: {
      const int id = gfx == 0x3F7 ? 0x12 : gfx == 0x3F8 ? 0x13 : gfx == 0x3F9 ? 0x14 : gfx == 0x3FD ? 3 : 5;
      if (Instance* in = at_pos(id)) { facing(in, a1); in->rot_z = a2; }
      break;
    }
    case 0x3FA: at_pos(0x15); break;
    case 0x3FB: at_pos(0x16); break;
    case 0x3FC: at_pos(0x17); break;
    case 0x3FE: gen_dir(0x107, at, a1); break;
    case 0x400: gen_dir(0x5A, at, -a1); break;
    case 0x401: gen_dir(0x5A, at, a1); break;
    case 0x402: gen_joint(0x59, 0); break;
    case 0x403: gen_joint(0x5E, 0); break;
    case 0x404: if (Instance* in = at_pos(0x18)) in->rot_z = a1; break;
    case 0x405: gen_at(0x2C, at); break;
    case 0x406: if (Instance* in = at_pos(4)) in->rot_z = a1; break;
    case 0x407: gen_at(0x3C, at); break;
    case 0x408: case 0x40A: case 0x40B:
      if (ParticleSystem::Generator* g = gen_appsrt(gfx == 0x408 ? 0x3E : gfx == 0x40A ? 0x241 : 0x242)) {
        std::memcpy(g->appsrt->translate, at, 12);
        g->appsrt->rot[2] = a1;
      }
      break;
    case 0x409: gen_joint(0xE2, 0); break;
    case 0x40C: gen_at(0x19, at); break;
    case 0x40D:
      if (ParticleSystem::Generator* g = gen_appsrt(0x19)) {
        std::memcpy(g->appsrt->translate, at, 12);
        FighterModel* fm = t ? model_of(*t) : nullptr;
        const float s = fm ? fm->scale() : 1.0f;
        g->appsrt->scale[0] = g->appsrt->scale[1] = g->appsrt->scale[2] = s;
      }
      break;
    case 0x40E: gen_at(0x43, at); break;
    case 0x40F: gen_at(0xE3, at); break;
    case 0x410: gen_at(0x22A, at); break;
    case 0x411: gen_at(0x4B, at); break;
    case 0x412: gen_joint(0x13, 0); break;
    case 0x413: gen_joint(0x37, 0); break;
    case 0x414: gen_joint(0xE1, 0); break;
    case 0x415: if (Instance* in = attach_child(0x25)) { in->has_scale = true; in->scale = a1; } break;
    case 0x416: gen_at(0x196, at); break;
    case 0x417: case 0x418: case 0x419: case 0x41A:   // the shield (its look: apply_shield_look)
      if (Instance* in = attach(gfx - 0x417 + 0xB)) { in->update = Update::Shield; in->shield = gfx; }
      break;
    case 0x41C: gen_at(0x5D, at); break;
    case 0x41D: at_pos(0xF); break;
    case 0x41E: gen_joint_scale(0x55, a1); break;
    case 0x41F: gen_at(0x5C, at); break;
    case 0x420: gen_at(0x159, at); break;
    case 0x421: gen_at(0x3F, at); break;
    case 0x422: gen_joint(0x5B, 0); break;
    case 0x423: if (Instance* in = attach(1)) in->rot_z = a1; break;
    case 0x424: if (Instance* in = attach(2)) in->rot_z = a1; break;
    case 0x425: gen_at(0x7E, at); break;
    case 0x426: gen_at(0x7F, at); break;
    case 0x428: gen_joint_scale(0xCA, a1); break;
    case 0x429: gen_joint_scale(0xCE, a1); break;
    case 0x42A: gen_joint_scale(0xCF, a1); break;
    case 0x42B:   // a KO's blast: turned to point back in, sized, coloured for the port (f2)
      if (Instance* in = at_pos(0x19)) { in->rot_z = a1; in->has_scale = true; in->scale = ko_scale_; in->ko_port = (int)a2 & 3; }
      break;
    case 0x42C: if (Instance* in = at_pos(0x1A)) in->rot_z = a1; break;
    case 0x42D: gen_at(0x121, at); break;
    case 0x42E: gen_dir(0x13C, at, a1); break;
    case 0x42F: facing(at_pos(0x20), a1); break;
    case 0x430: gen_dir(0x140, at, a1); break;
    case 0x431: facing(at_pos(0x21), a1); break;
    case 0x432:
      if (ParticleSystem::Generator* g = gen_appsrt(0x145)) {
        std::memcpy(g->appsrt->translate, at, 12);
        g->appsrt->scale[0] = g->appsrt->scale[1] = g->appsrt->scale[2] = a1;
      }
      break;
    case 0x433: gen_joint(0x115, 0); break;
    case 0x434: gen_at(0x14D, at); break;
    case 0x435: case 0x436: case 0x437:
      if (ParticleSystem::Generator* g = gen_appsrt(gfx == 0x435 ? 0x14E : gfx == 0x436 ? 0x153 : 0x156)) {
        std::memcpy(g->appsrt->translate, at, 12);
        g->appsrt->rot[1] = kHalfPi;
        g->appsrt->rot[2] = a1;
      }
      break;
    case 0x438:   // the fighter's turn copied, grown by the parameter each frame
      if (Instance* in = attach(0x22)) {
        in->has_rot_y = true;
        in->rot_y = t && t->now.facing < 0 ? -kHalfPi : kHalfPi;
        in->update = Update::ScaleFromParam;
        in->param = a1;
      }
      break;
    case 0x439: if (Instance* in = attach(0x23)) { in->has_scale = true; in->scale = a1; } break;
    case 0x43E: if (Instance* in = attach(0x24)) { in->has_scale = true; in->scale = a1; } break;   // EntryStart's beam
    case 0x41B: gen_joint_place(0x31, a1 > 0 ? a1 : own_scale()); break;
    case 0x427:   // six pieces thrown up, falling
      for (int i = 0; i < 6; ++i) {
        Instance* in = at_pos(0x1B);
        if (!in) break;
        in->update = Update::Thrown;
        in->lifetime = 0x28;
        in->vel[1] = 0.4f * ps_.randf() + 2.8f;
        in->fall = 0.2f;
        in->has_rot_y = true;
        in->rot_y = 2.0f * kPi * ps_.randf();
        in->vel[0] = std::sin(in->rot_y);
        in->vel[2] = std::cos(in->rot_y);
        in->rot_x_step = 0.5f;
      }
      break;
    case 0x43A: gen_at(0x193, at); break;
    case 0x43B: gen_at(0x192, at); break;
    case 0x43C: gen_at(0x1A0, at); break;
    case 0x43D: gen_joint(0x1AF, 0); break;
    case 0x43F: gen_place(0xCA, a1, 0); break;
    case 0x440: gen_dir(0x1D8, at, a1); break;
    case 0x441: gen_at(0x1FB, at); break;
    case 0x442: gen_at(0x1DC, at); break;
    case 0x443: gen_place(0x1F1, a1, 0); break;
    case 0x444: gen_at(0x1FF, at); break;
    case 0x445: gen_at(0x209, at); break;
    case 0x446: case 0x448:   // a generator carried at an offset from a joint (efLib_CreateGenerator_AppSRT_SetPos)
      if (have_joint) {
        ParticleSystem::Generator* g = gen_appsrt(gfx == 0x446 ? 0x1B : 0x92);
        if (g) for (int k = 0; k < 3; ++k) g->appsrt->translate[k] = jpos[k] + at[k];
      }
      break;
    case 0x447: sized(at_pos(0x28), a1); break;   // buried
    case 0x449: attach(0x26); break;
    case 0x44A: gen_place(0x237, 0.5f, 0); break;
    case 0x44B: gen_place(0x237, 1.0f, 0); break;
    case 0x44C: gen_place(0x237, 2.0f, 0); break;
    case 0x44D: gen_joint_scale(0x48, a1); break;
    case 0x44E: case 0x44F: case 0x450: case 0x451: case 0x457: case 0x458: case 0x459: case 0x45A:
      if (ParticleSystem::Generator* g = gen_joint_appsrt(0xDA + (gfx >= 0x457 ? gfx - 0x457 : gfx - 0x44E))) {
        g->appsrt->rot[1] = a1 < 0 ? -kHalfPi : kHalfPi;
        g->appsrt->scale[0] = g->appsrt->scale[1] = g->appsrt->scale[2] = a2;
      }
      break;
    case 0x452: gen_joint_place(0x21E, a1); break;
    case 0x45B: gen_joint_scale(0x8C, a1); break;
    case 0x45C: gen_joint_scale(0x8D, a1); break;
    case 0x45D: gen_joint_place(0x23F, a1); break;
    case 0x45E: gen_joint_place(0x240, a1); break;
    case 0x45F: gen_joint_scale(0x8E, a1); break;
    case 0x460: gen_joint_scale(0x99, a1); break;
    case 0x461: gen_joint_scale(0x95, a1); break;
    case 0x462: gen_joint_scale(0x219, a1); break;
    case 0x463: sized(attach(0x29), a1); break;
    case 0x464: sized(attach(0x2A), a1); break;
    case 0x465: gen_joint_scale(0x88, a1); break;
    case 0x466: gen_joint_scale(0x89, a1); break;
    case 0x467: gen_joint_scale(0x8A, a1); break;
    case 0x468: sized(attach(0x2C), a1); break;
    case 0x469: sized(attach(0x2E), a1); break;
    case 0x46A: gen_joint_place(0xAC, a1); break;
    case 0x46B: sized(attach(0x2B), a1); break;
    case 0x46C: gen_joint_place(0x9E, a1); break;
    case 0x46D: sized(attach(0x2D), a1); break;
    case 0x46E: gen_joint_scale(0xAE, a1); break;
    case 0x46F: gen_joint_scale(0xA0, a1); break;
    case 0x470: gen_joint_scale(0x21B, a1); break;
    case 0x471: gen_joint_scale(0x220, a1); break;
    case 0x472: gen_joint_scale(0x131, a1); break;
    case 0x473: gen_joint(0x82, 0); break;
    case 0x474: gen_at(0xF7, at); break;
    case 0x475: gen_at(0xFC, at); break;
    case 0x476: gen_at(0xFF, at); break;
    case 0x479: gen_at(0x3F2, at); break;   // coins: efAlt
    // ---- efAlt_Spawn: Mario's and Dr. Mario's (EfMrData.dat, bank 1)
    case 0x47A: facing(attach(0x3E8), a1); gen_joint(0x3E9, 1); break;   // a fireball leaving the hand
    case 0x47B: gen_at(0x3EB, at); break;
    case 0x47C: if (Instance* in = attach_scale(attach(0x3E9))) { in->update = Update::Tornado; in->shown_in = 349; } break;
    case 0x47D: gen_joint(0x3F0, 1); break;
    case 0x47E: gen_joint(0x3F1, 1); break;
    // Samus's (EfSsData.dat, bank 2)
    case 0x47F: gen_joint(0x7D4, 2); break;
    case 0x480: gen_joint(0x7D2, 2); break;
    case 0x481: gen_joint(0x7D3, 2); break;
    case 0x482: if (Instance* in = attach(0x7D0)) in->update = Update::ScaleRotYFromFighter; break;
    case 0x483: gen_at(0x7D7, at); break;
    case 0x484: gen_joint(0x7DB, 2); break;
    case 0x485: gen_joint(0x7DE, 2); break;
    case 0x486: facing(at_pos(0x7D1), a1); break;
    case 0x487: attach_scale(attach_child(0x7D2)); break;
    // Captain Falcon's (EfCaData.dat, bank 4); Ganondorf's are 0x50B to 0x50F (EfGnData.dat)
    case 0x48F: turned(attach_scale(attach(0xFA0))); turned(attach_scale(attach_to(0xFA1, joint2))); break;
    case 0x490: if (Instance* in = attach(0xFA2)) { in->update = Update::RotYZFromParamDir; in->param = a1; } break;
    case 0x491: attach(0xFA4); break;
    case 0x492: facing(attach_scale(attach(0xFA3)), a1); break;
    case 0x493: facing(attach_scale(attach(0xFA5)), a1); break;
    case 0x50B: turned(attach_scale(attach(0x4A38))); turned(attach_scale(attach_to(0x4A39, joint2))); break;
    case 0x50C: if (Instance* in = attach(0x4A3A)) { in->update = Update::RotYZFromParamDir; in->param = a1; } break;
    case 0x50D: attach(0x4A3B); break;
    case 0x50E: facing(attach_scale(attach(0x4A3C)), a1); break;
    case 0x50F: facing(attach_scale(attach(0x4A3D)), a1); break;
    // Kirby's (EfKbData.dat, bank 5)
    case 0x494:   // the Final Cutter: the blade, its light, the light at his feet
      if (Instance* in = attach_child(0x1388)) { in->update = Update::Cutter; in->lifetime = 0x41; }
      if (Instance* in = attach(0x1389)) { in->update = Update::Cutter; in->lifetime = 0x41; in->param = 1; }
      if (Instance* in = attach_to(0x138A, joint2)) { in->update = Update::Cutter; in->lifetime = 0x41; in->param = 1; }
      break;
    case 0x495: facing(attach_scale(attach(0x138B)), a1); break;
    case 0x496: attach(0x138C); break;
    case 0x497: turned(attach(0x138D)); break;
    case 0x498: attach_child(0x138E); break;
    case 0x499: attach_child(0x138F); break;
    case 0x49A: gen_joint_dir(0x138B, a1); break;
    case 0x49B: gen_joint(0x138F, 5); break;
    case 0x49C: gen_joint(0x1395, 5); break;
    case 0x49D:
      if (Instance* in = sized(at_pos(0x1390), own_scale())) {
        facing(in, a1);
        in->rot_z = a1 < 0 ? -a2 : a2;
        in->update = Update::JointZ;
      }
      break;
    case 0x49E: gen_at(0x206, at); break;
    // ---- Fox's and Falco's (EfFxData.dat, bank 3)
    case 0x488: attach_scale(attach(0xBB8)); break;   // the Reflector, held
    case 0x489: attach_scale(attach(0xBB9)); break;   // its start
    case 0x48A: attach_scale(attach(0xBBA)); break;   // a reflect
    case 0x48B: attach(0xBBB); break;                 // Fire Fox charging
    case 0x48C: if (Instance* in = attach(0xBBC)) in->update = Update::RotYZFromFighter; break;   // Fire Fox flying
    case 0x48D: gen_joint_dir(0xBC0, a1); break;      // the Illusion's streak
    case 0x48E:                                       // a laser's muzzle flash
      if (Instance* in = at_pos(0xBBD)) { in->has_rot_y = true; in->rot_y = kHalfPi; in->rot_z = a1; }
      break;
    // ---- efSync_Spawn's own: Link's and Young Link's (EfLkData.dat, bank 6)
    case 0x4BB: case 0x4BC:   // the Spin Attack: its ring, the sword's light
      turned(attach_scale(attach(gfx == 0x4BB ? 0x1770 : 0x1771)));
      if (Instance* in = attach_scale(attach_to(gfx == 0x4BB ? 0x1772 : 0x1773, joint2))) in->attach_orient = true;
      break;
    // Pikachu's and Pichu's (EfPkData.dat, bank 7)
    case 0x4BD: gen_joint(0x1B58, 7); break;
    case 0x4BE: gen_joint(0x1B5C, 7); break;
    case 0x4BF: gen_joint(0x1B5D, 7); gen_joint(0x5F, 0); break;
    case 0x4C0: attach(0x1B58); break;
    case 0x4C1: case 0x4C2: case 0x4C4: case 0x4C5: {
      static const int id[5] = {0x1B59, 0x1B5A, 0, 0x1B5B, 0x1B5C};
      if (Instance* in = turned(attach_scale(attach(id[gfx - 0x4C1])))) in->rot_z = a1;
      break;
    }
    case 0x4C3: if (ParticleSystem::Generator* g = gen_appsrt(0x24C)) std::memcpy(g->appsrt->translate, at, 12); break;
    // Donkey Kong's (EfDkData.dat, bank 8)
    case 0x4C6: turned(attach_scale(attach(0x1F40))); break;
    case 0x4C7: turned(attach_scale(attach(0x1F41))); break;
    case 0x4C8: facing(attach_scale(attach(0x1F42)), a1); break;
    case 0x4C9: facing(attach_scale(attach(0x1F43)), a1); break;
    case 0x4CA: attach_scale(attach(0x1F44)); break;
    case 0x4CB: attach_scale(attach(0x1F45)); break;
    case 0x4CC: turned(attach_scale(at_pos(0x1F46))); break;
    // Yoshi's (EfYsData.dat, bank 9), and an egg's shards (twelve, thrown every way)
    case 0x4CD: attach(0x2328); break;
    case 0x4CE: gen_at(0x2328, at); break;
    case 0x4CF: case 0x4D0:
      for (int i = 0; i < 12; ++i) {
        const bool first = ps_.randf() < 0.5f;
        Instance* in = at_pos(gfx == 0x4D0 ? (first ? 0x1C : 0x1D) : (first ? 0x1E : 0x1F));
        if (!in) break;
        sized(in, gfx == 0x4CF ? a1 : 1.0f);
        in->update = Update::Thrown;
        in->lifetime = 0x32;
        const float ry = 2.0f * kPi * ps_.randf(), rx = 2.0f * kPi * ps_.randf();
        in->has_rot_y = true;
        in->rot_y = ry;
        in->rot_x = rx;
        in->vel[0] = 2.0f * std::cos(rx) * std::sin(ry);
        in->vel[1] = 2.0f * std::sin(rx);
        in->vel[2] = 2.0f * std::cos(rx) * std::cos(ry);
        in->fall = 0.1f;
      }
      break;
    // Peach's (EfPeData.dat, bank 15)
    case 0x4D1: gen_joint(0x64, 0); break;
    case 0x4D2: at_pos(0x3A98); break;
    case 0x4D3: if (gen_joint_appsrt(0x172)) gen_joint_appsrt(0x173); break;
    case 0x4D4: gen_joint(0x11E, 0); break;
    // Jigglypuff's (EfPrData.dat, bank 11)
    case 0x4D5: gen_joint(0x2AF8, 0xB); break;
    case 0x4D6: attach_scale(attach(0x2AF8)); break;
    case 0x4D7: gen_joint(0x2AF9, 0xB); break;
    // Bowser's (EfKpData.dat, bank 12)
    case 0x4D8: gen_place(0x61, own_scale(), kHalfPi); break;
    case 0x4D9: facing(attach_scale(at_pos(0x2EE0)), a1); break;
    case 0x4DA:   // the Whirling Fortress: the second on the ground only
      attach_scale(attach(0x2EE1));
      if (Instance* in = attach_scale(attach(0x2EE2))) { in->update = Update::Fortress; in->shown_in = 359; }
      break;
    case 0x4DB: case 0x4DC: case 0x4DD: case 0x4DE: gen_joint_scale(0x2EE5 + (gfx - 0x4DB), own_scale()); break;
    case 0x4DF: gen_joint_scale(0x143, own_scale()); break;
    // Mewtwo's (EfMtData.dat, bank 13)
    case 0x4E0: attach(0x32C8); break;
    case 0x4E1: if (Instance* in = attach(0x32C9)) in->off[1] = at[1] * own_scale(); break;
    case 0x4E2: at_pos(0x32CA); break;
    case 0x4E3: gen_at(0x18A, at); break;
    case 0x4E4: gen_at(0x194, at); break;
    case 0x4E5: gen_joint(0x17D, 0); break;
    case 0x4E6: gen_joint(0x17E, 0); break;
    case 0x4E7: gen_at(0x196, at); break;
    case 0x4E8: at_pos(0x32CB); break;
    // The Ice Climbers' (EfIcData.dat, bank 14)
    case 0x4E9: gen_joint(0x36B0, 0xE); break;
    case 0x4EA: gen_joint(0x36B1, 0xE); break;
    case 0x4EB: gen_joint_dir(0x36B6, a1); break;
    case 0x4EC: gen_joint(0x36B7, 0xE); break;
    case 0x4ED: attach_child(0x36B0); break;
    // Ness's (EfNsData.dat, bank 10)
    case 0x4EE: attach(0x2710); break;
    case 0x4EF: attach(0x2711); break;
    case 0x4F0: attach_scale(attach(0x2712)); break;
    // Zelda's and Sheik's (EfZdData.dat, bank 17)
    case 0x4F4: attach_scale(attach_child(0x4268)); break;
    case 0x4F5: attach_scale(attach_child(0x4269)); break;
    case 0x4F6: attach_scale(attach(0x426A)); break;
    case 0x4F7: attach_scale(attach(0x426B)); break;
    case 0x4F8: gen_joint_scale(0x6E, own_scale()); break;
    case 0x4F9: gen_joint_scale(0x1C8, own_scale()); break;
    case 0x4FA: gen_joint_scale(0x166, own_scale()); break;
    case 0x4FB: gen_joint(0x71, 0); break;
    case 0x4FC: gen_joint(0x426D, 0x11); break;
    case 0x4FD: gen_joint(0x4271, 0x11); break;
    case 0x4FE: attach(0x426C); break;
    case 0x4FF: case 0x500: attach_scale(attach_to(0x426D, 1)); break;
    case 0x501:
      if (Instance* in = attach_scale(attach_to(0x426E, 1))) {
        facing(in, t ? t->now.facing : 1.0f);
        in->update = Update::Screw;   // efLib_Cb_LifetimeEndSpawn: sparkles as it ends
        in->lifetime = 6;
      }
      break;
    case 0x502: gen_joint(0x1A6, 0); break;
    case 0x503: gen_at(0x6A, at); break;
    case 0x504: gen_place(0x6D, own_scale(), 0); break;
    case 0x505: gen_place(0x79, own_scale(), 0); break;
    // Luigi's (EfLgData.dat, bank 18)
    case 0x506: gen_at(0x4658, at); break;
    case 0x507: facing(attach(0x4650), a1); gen_joint(0x4650, 0x12); break;
    case 0x508: gen_at(0x4652, at); break;
    case 0x509: if (Instance* in = attach_scale(attach(0x4651))) { in->update = Update::Tornado; in->shown_in = 357; } break;
    case 0x50A: gen_joint(0x5F, 0); break;
    // Marth's and Roy's
    case 0x4F1: gen_joint_dir(0x3E80, a1); break;    // Counter
    case 0x4F2: if (Instance* in = attach_scale(attach(0x3E80))) in->update = Update::RotYFromDir; break;   // Shield Breaker
    case 0x4F3: if (Instance* in = attach_scale(attach(0x3E81))) in->update = Update::RotYFromDir; break;
    case 0x510: gen_joint_dir(0xBF68, a1); break;
    case 0x511: if (Instance* in = attach_scale(attach(0xBF68))) in->update = Update::RotYFromDir; break;
    case 0x512: if (Instance* in = attach_scale(attach(0xBF69))) in->update = Update::RotYFromDir; break;
    default: break;
  }
  // efSync_Spawn's animation queue: the new model at frame 0, its particle keys there.
  for (size_t i = made_from_; i < live_.size(); ++i) {
    pose(live_[i]);
    fire_keys(live_[i], 0, 0, true);
  }
  return made;
}

bool EffectWorld::dol_word(uint32_t at, uint32_t* out) const {
  uint8_t b[4];
  if (!disc_.dol_read || at < 0x80003000u || at > 0x817FFFFCu || !disc_.dol_read(at, b, 4)) return false;
  *out = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
  return true;
}

// ft_80084A80: what the stage's floors are made of has an effect of its own on some (mpLib_803BF248: a
// ground kind's twenty materials): the water of Fountain of Dreams, the snow of Icicle Mountain.
int EffectWorld::floor_gfx(const Track& t, int what) {
  if (t.now.airborne || ground_kind_ < 0 || t.now.ground < 0 || (size_t)t.now.ground >= floor_material_.size()) return -1;
  const uint32_t material = floor_material_[(size_t)t.now.ground];
  uint32_t list = 0, entry = 0, gfx = 0;
  if (material >= 20 || !dol_word(0x803BF248u + 8u * (uint32_t)ground_kind_ + 4, &list) || !dol_word(list + 4 * material, &entry) ||
      !dol_word(entry + (what == 0 ? 0x18u : what == 1 ? 0x34u : 0x50u), &gfx)) return -1;
  return (int)gfx;
}

void EffectWorld::spawn(int id, const float pos[3], float param) { ef_sync(id, -1, -1, pos, &param, nullptr); }

void EffectWorld::hit(const HitEvent& h) {
  if (h.clank) { ef_sync(0x41C, -1, -1, h.pos, nullptr, nullptr); return; }   // (no one hurt)
  static const int kHitEffect[17] = {1000, 1002, 1001, 1004, 1145, 1005, -1, -1, -1, 1000, 1000, -1, -1, 1046, -1, -1, 0};
  int element = h.element, severity = h.severity;
  if (h.item >= 0) item_hit(h.item, h.item_state, &element, &severity);
  const int effect = element >= 0 && element < 17 ? kHitEffect[element] : 1000;
  const float damage = (float)(uint32_t)std::max(0.0f, h.damage + 0.5f);
  // A throw's damage, dealt as the thrown fighter is let go (it leaves ThrownF/B/Hi/Lw/LwWomen),
  // makes no spark (a throw's own hitbox, striking while it is held, does).
  if (frames_ && !h.released) {
    auto thrown = [](const replay::FighterFrame* f) { return f && ((f->action >= 0xEF && f->action <= 0xF3) || (f->action >= 0x113 && f->action <= 0x115)); };
    const replay::FighterFrame* was = frames_->at(h.port, h.follower, h.frame - 1);
    if (thrown(was) && !thrown(frames_->at(h.port, h.follower, h.frame))) return;
    if (was && was->action >= 0x10A && was->action <= 0x125 && !(was->action >= 0x113 && was->action <= 0x115)) return;   // carried, swallowed
  }
  // Knocked down into the floor it stood on (ftCo_8008DCE0): it bounces off, with a fall's ring.
  if (frames_ && h.angle > 180.0f && h.angle < 360.0f) {
    const replay::FighterFrame* now = frames_->at(h.port, h.follower, h.frame);
    const replay::FighterFrame* was = frames_->at(h.port, h.follower, h.frame - 1);
    const float down = h.angle <= 270.0f ? h.angle - 180.0f : 360.0f - h.angle;
    if (now && was && !was->airborne && now->action >= 0x57 && now->action <= 0x5B && 0.017453292f * down > ftcommon_bounce_) {
      const float at[3] = {now->x, now->y, 0.0f};
      spawn(0x406, at, 0.0f);
    }
  }
  switch (effect) {
    case 1000:   // ftColl_80078538
      if (h.knockback < ftcommon_kb_limit_) spawn(0x3E8, h.pos, damage);
      else spawn(0x3F3, h.pos, 0);
      if (severity >= 1) {
        if (h.spark_variant == 0) { if (ps_.randi(ftcommon_spark_odds_) == 0) spawn(0x3EF, h.pos, h.facing); }
        else if (h.spark_variant == 1) ps_.randi(4);
      }
      break;
    case 1001: case 1002: case 1004: case 1046: case 1145: spawn(effect, h.pos, 0); break;
    case 1005: spawn(effect, h.pos, h.facing); break;
    default: break;
  }
}

// ---------------------------------------------------------------- the world over time

void EffectWorld::reset(int32_t frame) {
  ps_.reset();
  live_.clear();
  item_joints_.clear();
  key_joints_.clear();
  swords_.clear();
  item_runs_.clear();
  crowd_ = Crowd{};
  ko_heard_.clear();
  clanked_ = INT32_MIN;
  off_first_ = -1;
  off_count_ = 0;
  flash_.clear();
  flash_on_ = false;
  frame_ = frame;
  for (StageEmitter& e : emitters_) { e.started = INT32_MIN; e.gen = 0; }
  for (size_t i = 0; i < tracks_.size(); ++i) {
    Track& t = tracks_[i];
    const int port = t.port, follower = t.follower;
    Track kept;   // the whole match's, worked out once
    kept.full = std::move(t.full);
    kept.charge = std::move(t.charge);
    kept.charge_walk = std::move(t.charge_walk);
    t = std::move(kept);
    t.port = port;
    t.follower = follower;
  }
}

// A frame as the game runs it: the fighters (their scripts and specials spawn effects; the
// collision phase spawns the hits'), the items, then the effects update (lifetime, animation, its
// particle keys), then the particle system (particles, generators), and the lists are sorted for
// drawing.
void EffectWorld::step(int32_t frame) {
  ps_.seed(frame_seed(frame - first_));
  frame_ = frame;
  sound_draws_ = 0;
  take_dice();
  // Fighter_procUpdate: its script, then its colour animations (ftCo_800C0408); a KO's effects.
  for (size_t i = 0; i < tracks_.size(); ++i) {
    step_kos((int)i);
    step_fighter((int)i);
    if (!tracks_[i].col_stepped) step_colanims((int)i);
    tracks_[i].col_stepped = false;
  }
  if (hud_bursts_) {   // (in the frames' order)
    auto b = std::lower_bound(hud_bursts_->begin(), hud_bursts_->end(), frame, [](const HudBurst& e, int32_t f) { return e.frame < f; });
    for (; b != hud_bursts_->end() && b->frame == frame; ++b) ef_sync(0x474, -1, -1, b->pos, nullptr, nullptr);
  }
  step_items(frame);
  item_effects(frame);
  step_stage(frame);
  // lbBgFlash_Proc: the picture's flash a step (its proc runs before the collision phase, so a
  // hit's flash shows from the next frame).
  if (flash_col_.loaded()) {
    if (flash_.step(flash_col_, nullptr)) flash_.clear();
    flash_on_ = flash_.color_on;
    if (flash_on_) std::memcpy(flash_rgba_, flash_.color, 4);
  }
  auto it = std::lower_bound(hits_.begin(), hits_.end(), frame, [](const HitEvent& e, int32_t f) { return e.frame < f; });
  for (; it != hits_.end() && it->frame == frame; ++it) { hit(*it); hit_colanim(*it); }
  if (sounds_on_) step_sounds(frame);
  for (size_t i = 0; i < live_.size();) {
    Instance& in = live_[i];
    const Track* parent = in.parent >= 0 && (size_t)in.parent < tracks_.size() ? &tracks_[(size_t)in.parent] : nullptr;
    if (in.hitlag_pause && parent && parent->frozen) { ++i; continue; }   // efLib_PauseAll
    if (in.lifetime && --in.lifetime == 0) {
      for (const PsJointRef& j : in.joints) if (j) ps_.kill_attached(j.get());
      live_.erase(live_.begin() + (std::ptrdiff_t)i);
      continue;
    }
    if (in.update == Update::Thrown) {   // efLib_Cb_SetOffset_FromParams, efLib_Cb_Fall_FromParamY
      in.vel[1] -= in.fall;
      for (int k = 0; k < 3; ++k) in.pos[k] += in.vel[k];
      in.rot_x += in.rot_x_step;
    }
    float from = in.time;
    if (in.request >= 0) { in.time = (float)in.request; from = in.time - 1.0f; in.request = -1; }
    else in.time += 1.0f;
    pose(live_[i]);
    fire_keys(live_[i], from, live_[i].time, false);
    if (in.update == Update::Cutter && in.lifetime == 1) { in.lifetime = 6; in.request = 60; }   // held to its end
    if (in.update == Update::Screw && in.lifetime == 1) {
      ps_.generator_attached(0, 0, 0x1AB, joint_ref(in.parent, 85));
      in.update = Update::None;
      in.lifetime = 0x27;
    }
    ++i;
  }
  for (Track& t : tracks_) refresh_joint_refs(t);
  ps_.step();
  ps_.sort();
}

void EffectWorld::seek(int32_t frame, int32_t first_frame) {
  use();
  sounds_.clear();
  if (!loaded()) return;
  first_ = first_frame;
  if (frame == frame_) return;
  bool rebuilt = false;
  if (frame_ == INT32_MIN || frame < frame_ || frame - frame_ > kWindow) {
    const int32_t start = std::max(first_frame, frame - kWindow);
    rebuilt = frame > first_frame;
    reset(start - 1);
    // The stage's own particles live longer than the window (Battlefield's: generators of about 400
    // frames, particles of 300): run them alone from further back.
    if (!emitters_.empty())
      for (int32_t k = std::max(first_frame, start - kStageWindow); k < start; ++k) step_stage_only(k);
  }
  while (frame_ < frame) step(frame_ + 1);
  if (rebuilt) sounds_.clear();
}

void EffectWorld::step_stage_only(int32_t frame) {
  ps_.seed(frame_seed(frame - first_));
  step_emitters(frame);
  ps_.step();
  ps_.sort();
}

bool EffectWorld::seek_live(int32_t frame, int32_t first_frame) {
  use();
  sounds_.clear();
  if (!loaded()) return false;
  first_ = first_frame;
  if (frame == frame_ && !catching_up_) return true;
  if (frame_ == INT32_MIN || frame < frame_ || frame - frame_ > kWindow + 60) {   // (as seek: from a little before)
    const int32_t start = std::max(first_frame, frame - kWindow);
    reset(start - 1);
    stage_warm_ = emitters_.empty() ? start : std::max(first_frame, start - kStageWindow);
    catching_up_ = true;
  }
  if (!catching_up_) {
    while (frame_ < frame) step(frame_ + 1);
    return true;
  }
  // So much a frame, whatever there is to catch up on: the player's own game goes on beside it.
  for (int n = 0; n < kCatchUpStage && stage_warm_ <= frame_; ++n) step_stage_only(stage_warm_++);
  if (stage_warm_ > frame_)
    for (int n = 0; n < kCatchUp && frame_ < frame; ++n) { step(frame_ + 1); stage_warm_ = frame_ + 1; }
  catching_up_ = frame_ < frame;
  sounds_.clear();
  return !catching_up_;
}

void EffectWorld::draw(Canvas& c, const View3D& view) {
  draw_solid(c, view);
  draw_rest(c, view);
}

void EffectWorld::draw_solid(Canvas& c, const View3D& view) {
  use();
  if (!live_ready()) return;
  for (Track& t : tracks_) t.posed = INT32_MIN;   // the preview may have posed the fighters since
  View3D v = view;
  v.passes = View3D::kSolid | View3D::kCutOut;
  draw_platforms(c, v);
  draw_items(c, v);
}

void EffectWorld::draw_rest(Canvas& c, const View3D& match) {
  use();
  if (!live_ready()) return;
  View3D view = match;
  view.passes = View3D::kClear;
  draw_platforms(c, view);
  items_drawn_ = trails_drawn_ = 0;
  draw_items(c, view);
  view.passes = View3D::kEveryPass;
  draw_trails(c, view);
  view.fog = nullptr;   // the camera turns it off before the effects (fn_800301D0)
  for (Instance& in : live_) {
    Desc* d = desc(in.gfx);
    if (!d) continue;
    pose(in);
    if (d->matanim) d->model->apply_texture_animation(file(in.gfx / 1000)->archive, d->matanim, in.time);
    if (in.shield) apply_shield_look(in);
    if (in.ko_port >= 0 && d->model->joints().size() > 1) {   // efLib_SetTevKonstColor on its child
      const int p = in.ko_port & 3;
      int child = -1;
      for (size_t j = 1; j < d->model->joints().size(); ++j) if (d->model->joints()[j].parent == 0) { child = (int)j; break; }
      if (child >= 0) d->model->set_texture_tev(child, 0, ko_colors_[1][p], ko_colors_[0][p], -1);   // (the console reads the two from the last: 800659b4, 800659bc)
    }
    d->model->draw(c, view);
  }
  // The camera for particles facing it.
  const Mtx34 inv = view.view.inverse();
  const float eye[3] = {inv.m[0][3], inv.m[1][3], inv.m[2][3]}, up[3] = {inv.m[0][1], inv.m[1][1], inv.m[2][1]};
  ps_.set_camera(eye, up);
  ps_.draw(c, view, 1u | 4u);   // GX link 7: particle links 0 and 2
}

void EffectWorld::draw_hud(Canvas& c, const View3D& view) {
  if (!live_ready()) return;
  const Mtx34 inv = view.view.inverse();
  const float eye[3] = {inv.m[0][3], inv.m[1][3], inv.m[2][3]}, up[3] = {inv.m[0][1], inv.m[1][1], inv.m[2][1]};
  ps_.set_camera(eye, up);
  ps_.draw(c, view, 2u);        // GX link 8: link 1 (0xF7, 0xFC, 0xFF)
}

}  // namespace launcher
