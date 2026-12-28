// A stage drawn by the launcher (stage_model.h). Layouts from the decomp's gr/types.h: map_head
// (UnkStageDat) +0x00 the point lists (MapJointRemapEntry: joint tree, s16 pairs of joint index and
// point id, their count) and +0x04 their count, +0x08 the model groups (UnkStageDat_x8_t, 0x34 bytes:
// joint, AnimJoint*[], MatAnimJoint*[], ShapeAnimJoint*[], perspective camera, -, LightList*[],
// fog) and +0x0C their count.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "stage_model.h"

#include <algorithm>

#include <cmath>
#include <cstring>
#include <functional>
#include <string>

#include "hsd_anim.h"
#include "stage_table.h"

namespace launcher {

namespace {
constexpr int kFountain = 2, kVenom = 22, kBattlefield = 31;
constexpr float kCorneriaShipY = 250.0f;
uint32_t rand_step(uint32_t s) { return s * 214013u + 2531011u; }
int randi(uint32_t& s, int n) { s = rand_step(s); return (int)(((s >> 16) * (uint32_t)n) >> 16); }   // HSD_Randi

float f32of(const Archive& a, uint32_t at) {
  uint32_t w = 0;
  a.u32(at, &w);
  float v;
  std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : 0.0f;
}
}  // namespace

// coll_data (mpLib's): its vertices (+0, count +4: x y floats), its lines (+8, count +0xC: 0x10
// bytes: the two vertices, the lines joined at the first and at the second, -, -, its kind at +0xC: 1 a floor; its
// flags at +0xE: 0x0200 a ledge can be caught on it).
void StageModel::read_ledges() {
  ledges_.clear();
  floors_.clear();
  uint32_t coll = 0, verts = 0, lines = 0, nv = 0, nl = 0;
  if (!archive_.root("coll_data", &coll) || !archive_.pointer(coll, &verts) || !archive_.u32(coll + 4, &nv) ||
      !archive_.pointer(coll + 8, &lines) || !archive_.u32(coll + 0xC, &nl) || nv > 4096 || nl > 4096)
    return;
  auto half = [&](uint32_t at) { const uint8_t* b = archive_.bytes(at, 2); return b ? (uint16_t)(b[0] << 8 | b[1]) : (uint16_t)0xFFFF; };
  auto is_floor = [&](uint16_t i) { return i < nl && (half(lines + 0x10u * i + 0xC) & 1); };
  {
    std::vector<int> index(nl, -1);
    for (uint32_t i = 0; i < nl; ++i) {
      const uint32_t at = lines + 0x10u * i;
      const uint16_t a = half(at), b = half(at + 2);
      if (!is_floor((uint16_t)i) || a >= nv || b >= nv) continue;
      index[i] = (int)floors_.size();
      StageFloor f;
      f.x0 = f32of(archive_, verts + 8u * a) * scale_; f.y0 = f32of(archive_, verts + 8u * a + 4) * scale_;
      f.x1 = f32of(archive_, verts + 8u * b) * scale_; f.y1 = f32of(archive_, verts + 8u * b + 4) * scale_;
      f.before = half(at + 4); f.after = half(at + 6);   // line numbers for now
      floors_.push_back(f);
    }
    for (StageFloor& f : floors_) {
      f.before = f.before >= 0 && (uint32_t)f.before < nl ? index[(size_t)f.before] : -1;
      f.after = f.after >= 0 && (uint32_t)f.after < nl ? index[(size_t)f.after] : -1;
    }
  }
  for (uint32_t i = 0; i < nl; ++i) {
    const uint32_t at = lines + 0x10u * i;
    if (!(half(at + 0xC) & 1) || !(half(at + 0xE) & 0x200)) continue;
    const uint16_t v[2] = {half(at), half(at + 2)}, joined[2] = {half(at + 4), half(at + 6)};
    for (int end = 0; end < 2; ++end) {
      if (is_floor(joined[end]) || v[end] >= nv) continue;
      ledges_.push_back({f32of(archive_, verts + 8u * v[end]) * scale_, f32of(archive_, verts + 8u * v[end] + 4) * scale_});
    }
  }
}

// A light set (a NULL-terminated array of LightLists: {HSD_LightDesc*, HSD_LightAnim**}) as
// Ground_801C20E0 leaves it: when one of its lights is named in map_head's override table (+0x18,
// count +0x1C: {desc, flags byte}) with a flag set, every light but the ambient ones keeps only what
// its entry says (0x80 specular, 0x40 diffuse, 0x20 neither: kept, lighting nothing) and one without
// an entry is dropped. Positions scaled by the stage's size (Ground_801C2374). The stage's own set
// loops a light's animations when they are flagged in the shadow table (+0x20, count +0x24:
// {HSD_LightAnim*, flag}: Ground_801C43C4); the fighters' plays once (ftCo_8009F4A4). The file can
// loop either itself (AOBJ_LOOP), and `all_loop` does (a stage whose code does).
void StageModel::load_light_set(uint32_t lists, bool loop_by_shadow_table, bool all_loop, std::vector<SetLight>& out) const {
  out.clear();
  uint32_t head = 0, table = 0, entries = 0;
  archive_.root("map_head", &head);
  const bool have_table = head && archive_.pointer(head + 0x18, &table) && archive_.u32(head + 0x1C, &entries);
  auto override_of = [&](uint32_t desc, uint8_t* flags) {
    if (!have_table) return false;
    for (uint32_t i = 0; i < entries && i < 256; ++i) {
      uint32_t d = 0;
      if (!archive_.pointer(table + 8 * i, &d)) continue;
      if (d != desc) continue;
      const uint8_t* b = archive_.bytes(table + 8 * i + 4, 1);
      if (!b) return false;
      *flags = *b;
      return true;
    }
    return false;
  };
  auto f = [&](uint32_t at) { uint32_t w = 0; archive_.u32(at, &w); float x; std::memcpy(&x, &w, 4); return std::isfinite(x) ? x : 0.0f; };
  struct Entry { uint32_t desc; uint32_t anims; };
  std::vector<Entry> set;
  for (uint32_t i = 0; i < 16; ++i) {
    uint32_t list = 0, desc = 0, anims = 0;
    if (!archive_.pointer(lists + 4 * i, &list)) break;
    if (!archive_.pointer(list, &desc)) continue;
    archive_.pointer(list + 4, &anims);
    set.push_back({desc, anims});
  }
  bool matched = false;
  for (const Entry& e : set) { uint8_t fl = 0; if (override_of(e.desc, &fl) && (fl & 0xE0)) { matched = true; break; } }
  // Each light by its own animation's entry, when the first light has animations at all.
  uint32_t shadows = 0, shadow_count = 0;
  const bool may_loop = loop_by_shadow_table && !set.empty() && set[0].anims && head && archive_.pointer(head + 0x20, &shadows) && archive_.u32(head + 0x24, &shadow_count);
  auto loops = [&](uint32_t anim) {
    for (uint32_t i = 0; may_loop && i < shadow_count && i < 64; ++i) {
      uint32_t a = 0;
      if (!archive_.pointer(shadows + 8 * i, &a) || a != anim) continue;
      const uint8_t* b = archive_.bytes(shadows + 8 * i + 4, 1);
      return b && (*b & 0x80);
    }
    return false;
  };
  for (const Entry& e : set) {
    uint16_t flags = 0;
    archive_.u16(e.desc + 8, &flags);
    SetLight sl;
    sl.at = e.desc;
    Light3D& l = sl.light;
    l.type = flags & 3;
    l.diffuse = (flags & (1u << 2)) != 0;
    l.specular = (flags & (1u << 3)) != 0;
    l.shadow = (flags & 0x400) != 0;
    if (matched && l.type != 0) {
      uint8_t fl = 0;
      if (!override_of(e.desc, &fl) || !(fl & 0xE0)) continue;
      l.diffuse = (fl & 0x40) != 0;
      l.specular = (fl & 0x80) != 0;
      l.shadow = (fl & 0x20) != 0;
    }
    if (flags & (1u << 5)) continue;   // hidden
    if (const uint8_t* b = archive_.bytes(e.desc + 0x0C, 4)) std::memcpy(l.color, b, 4);
    uint32_t p = 0;
    if (archive_.pointer(e.desc + 0x10, &p)) for (int k = 0; k < 3; ++k) l.pos[k] = f(p + 4 + 4 * (uint32_t)k) * scale_;
    if (archive_.pointer(e.desc + 0x14, &p)) for (int k = 0; k < 3; ++k) l.interest[k] = f(p + 4 + 4 * (uint32_t)k) * scale_;
    read_light_falloff(archive_, e.desc, l);
    uint32_t anim = 0;
    if (e.anims && archive_.pointer(e.anims, &anim)) {
      uint32_t place = 0;
      archive_.pointer(anim + 4, &sl.aobj);
      if (archive_.pointer(anim + 8, &place)) archive_.pointer(place, &sl.pos_aobj);
      if (archive_.pointer(anim + 0x0C, &place)) archive_.pointer(place, &sl.interest_aobj);
      sl.loop = all_loop || loops(anim);
    }
    out.push_back(sl);
  }
}

bool StageModel::shadow_light(float pos[3]) const {
  const std::vector<Light3D>& ls = fighter_lights();
  const Light3D* found = nullptr;
  for (const Light3D& l : ls) {
    if (l.type != 0) found = &l;
    if (l.shadow) { found = &l; break; }
  }
  if (!found) return false;
  // lbShadow_8000F38C: the light's position less its interest (HSD_LObjGetInterest), the shadow's
  // camera that far from the fighter.
  for (int k = 0; k < 3; ++k) pos[k] = found->pos[k] - found->interest[k];
  return true;
}

// The set at `frame`: each light's colour animation (LObjUpdateFunc: LITC_R/G/B/A, 9-11 and 22, a
// track's value times 255) and its place's and interest's (WObjUpdateFunc: 4 a path, 5-7 x, y and z;
// not scaled by the stage's size) from their start, held at their end unless they loop.
void StageModel::light_set_at(const Archive& a, const std::vector<SetLight>& set, float frame, std::vector<Light3D>& out) {
  out.resize(set.size());
  for (size_t i = 0; i < set.size(); ++i) {
    out[i] = set[i].light;
    // Each track's value at `frame`.
    auto tracks = [&](uint32_t aobj, auto&& use) {
      if (!aobj) return;
      auto f = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float x; std::memcpy(&x, &w, 4); return std::isfinite(x) ? x : 0.0f; };
      const float end = std::max(0.0f, f(aobj + 4)), at = std::max(0.0f, frame);
      uint32_t flags = 0;
      a.u32(aobj, &flags);
      const bool loop = set[i].loop || (flags & (1u << 29));   // AOBJ_LOOP
      const float t = loop && end > 0 ? std::fmod(at, end) : std::min(at, end);
      uint32_t fobj = 0;
      for (bool more = a.pointer(aobj + 8, &fobj); more; more = a.pointer(fobj, &fobj)) {
        uint32_t length = 0, data = 0;
        a.u32(fobj + 4, &length);
        const uint8_t* h = a.bytes(fobj + 0x0C, 3);
        if (!h || !a.pointer(fobj + 0x10, &data)) continue;
        if (const uint8_t* b = a.bytes(data, length)) use(h[0], evaluate_track(b, length, (int16_t)f(fobj + 8), h[1], h[2], t));
      }
    };
    tracks(set[i].aobj, [&](int type, float v) {
      const int ch = type == 9 ? 0 : type == 10 ? 1 : type == 11 ? 2 : type == 22 ? 3 : -1;
      if (ch >= 0) out[i].color[ch] = (uint8_t)std::clamp(255.0f * v, 0.0f, 255.0f);
    });
    auto place = [&](uint32_t aobj, float* to) {
      tracks(aobj, [&](int type, float v) {
        if (type == 4) path_point(a, aobj, std::clamp(v, 0.0f, 1.0f), to);
        else if (type >= 5 && type <= 7) to[type - 5] = v;
      });
    };
    place(set[i].pos_aobj, out[i].pos);
    place(set[i].interest_aobj, out[i].interest);
  }
}

std::vector<BgChange> battlefield_changes(const replay::Frames& fr, int32_t last) {
  std::vector<BgChange> out;
  if (fr.stage != kBattlefield || !fr.has_seeds || fr.seeds.empty()) return out;
  auto seed_at = [&](int32_t frame, uint32_t* s) {
    if (frame < fr.first || frame > last || (size_t)(frame - fr.first) >= fr.seeds.size()) return false;
    *s = fr.seeds[(size_t)(frame - fr.first)];
    return true;
  };
  constexpr int kGroups[3] = {1, 2, 4};
  uint32_t s = fr.start_seed;
  if (fr.items_on) s = rand_step(s);   // one draw comes first when items spawn (state log, items on)
  // The wait runs out the frame its count, taken down one a frame from the first, is found below 0.
  int32_t start = fr.first + (randi(s, 1200) + 2400) + 1;
  int curr = 1;
  while (start <= last && out.size() < 64) {
    BgChange c;
    c.start = start;
    c.pick = start + 400;     // the controller's animation over (grAnime_801C83D0)
    c.remove = start + 600;   // the old background's overlay over (grLib_801C96E8)
    c.prev = c.next = curr;
    if (seed_at(c.pick, &s)) {
      do c.next = kGroups[randi(s, 3)]; while (c.next == curr);
      curr = c.next;
    }
    out.push_back(c);
    if (!seed_at(c.remove, &s)) break;
    start = c.remove + (randi(s, 1200) + 2400) + 2;
  }
  return out;
}

StageModel::Source StageModel::find_source(const FighterFiles& files, int stage) {
  Source src;
  auto word = [&](uint32_t at, uint32_t* out) {
    uint8_t b[4];
    if (!files.dol_read || !files.dol_read(at, b, 4)) return false;
    *out = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    return true;
  };
  uint32_t kind = 0, data = 0, name = 0;
  if (stage < 0 || stage >= kStageIds || !word(kStageIdTable + 12u * (uint32_t)stage, &kind) || kind >= (uint32_t)kGroundKinds ||
      !word(kStageDataTable + 4 * kind, &data) || !data || !word(data + 4, &src.callbacks) || !word(data + 8, &name) || !name)
    return Source();
  for (uint32_t i = 0; i < 32; ++i) {
    char ch = 0;
    if (!files.dol_read(name + i, &ch, 1) || !ch) break;
    if (ch != '/') src.file += ch;
  }
  if (src.file.compare(0, 2, "Gr") != 0) return Source();
  return src;
}

bool StageModel::load(Canvas& canvas, const FighterFiles& files, int stage, const replay::Frames* match) {
  bg_changes_.clear();
  bg_scripts_[0] = bg_scripts_[1] = 0;
  parts_.clear();
  lights_.clear();
  points_.clear();
  file_.clear();
  base_ = 0;
  id_ = -1;
  fov_ = 30.0f;
  fog_ = Fog3D();
  fog_type_ = 0;
  camera_ = StageCamera();
  groups_.clear();
  match_ = match;   // the camera is worked out before set_match
  planned_ = (size_t)-1;
  loop_quakes_.clear();
  fog_fades_.clear(); fog_off_.clear();
  ground_files_.clear();
  // Nothing of the stage before it, should this one not load (the preview then runs without a stage).
  archive_ = Archive();
  scale_ = 1.0f;
  ledges_.clear();
  floors_.clear();
  fighter_lights_.clear();
  reflection_part_ = column_part_ = screen_part_ = -1;
  pool_found_ = false;
  if (!files.disc_file) return false;
  const Source source = find_source(files, stage);
  if (source.file.empty()) return false;
  // A name without an ending has the language's (lbFile_800168A0): .usd on the US game, else .dat.
  std::vector<uint8_t> bytes;
  std::string name = source.file;
  if (name.find('.') == std::string::npos) {
    name = source.file + ".usd";
    if (!files.disc_file(name.c_str(), bytes)) { name = source.file + ".dat"; bytes.clear(); }
  }
  if ((bytes.empty() && !files.disc_file(name.c_str(), bytes)) || !archive_.load(std::move(bytes))) return false;
  file_ = name;
  id_ = stage;
  uint32_t head = 0, groups = 0, count = 0;
  if (!archive_.root("map_head", &head) || !archive_.pointer(head + 8, &groups) || !archive_.u32(head + 0x0C, &count)) return false;
  // The stage's size (grGroundParam's first value): the game hangs every model group under a joint
  // of this scale (Ground_801C1C48's get_jobj_inline), so its marked points (the camera's limits,
  // the blast zones) and its lights' positions (Ground_801C2374) are scaled too.
  scale_ = 1.0f;
  uint32_t gp = 0;
  if (archive_.root("grGroundParam", &gp)) {
    const float v = f32of(archive_, gp);
    if (v > 0.01f && v < 100.0f) scale_ = v;
  }
  read_ledges();
  // The groups its callbacks mark for the lights and the fog (the first of each: Ground_801C466C, 801C1E94).
  int light_group = -1, fog_group = -1;
  for (uint32_t i = 0; i < count && i < 256; ++i) {
    uint8_t flags = 0;
    if (!files.dol_read(source.callbacks + 0x14u * i + 0x10, &flags, 1)) break;
    if ((flags & 0x80) && light_group < 0) light_group = (int)i;
    if ((flags & 0x40) && fog_group < 0) fog_group = (int)i;
  }
  std::vector<StageGroupRow> rows;
  std::vector<int> riders;
  for (const StageGroupRow& r : kStageGroups) if (r.stage == stage) { rows.push_back(r); riders.push_back(-1); }
  if (stage == 23)
    for (int i = 0; i < (int)(sizeof kPokeFloats / sizeof kPokeFloats[0]); ++i) { rows.push_back({23, kPokeFloats[i], 0, kGroupMoves}); riders.push_back(i); }
  if (rows.empty())
    for (int g : {0, light_group, fog_group}) {
      bool have = g < 0 || g > 127;
      for (const StageGroupRow& r : rows) have = have || r.group == g;
      if (!have) { rows.push_back({(int8_t)stage, (int8_t)g, 0, 0}); riders.push_back(-1); }
    }
  uint32_t shared = 0;
  screen_ = StadiumScreen();
  screen_part_ = -1;
  for (int layer : {2, 1, 0, 3}) for (size_t ri = 0; ri < rows.size(); ++ri) {
    const StageGroupRow& row = rows[ri];
    const int g = row.group;
    if (row.layer != layer || (uint32_t)g >= count) continue;
    const uint32_t desc = groups + 0x34u * (uint32_t)g;
    uint32_t joint = 0;
    if (!archive_.pointer(desc, &joint)) continue;
    Part p;
    p.group = g;
    p.layer = layer;
    p.archive = &archive_;
    p.desc = desc;
    p.timed = (row.flags & kGroupTimed) != 0;
    p.late = stage == 8 && g == 3;   // Yoshi's Story: started joint by joint (grStory's group 3)
    if (stage == 3 && g == 5) p.ground = 5;
    p.model = std::make_unique<HsdModel>();
    if (!p.model->load_at(canvas, archive_, joint, shared)) continue;
    base_ = shared = p.model->base();
    if (stage == 3 && g == 1) screen_part_ = (int)parts_.size();   // Pokemon Stadium's display (PsType_Display)
    // Its animations: the file has a list of each kind, and a loop flag for each (+0x28).
    auto anim_of = [&](uint32_t kind_at, uint32_t i) { uint32_t l = 0, a = 0; return archive_.pointer(desc + kind_at, &l) && archive_.pointer(l + 4 * i, &a) ? a : 0u; };
    auto loops = [&](uint32_t i) { uint32_t l = 0; const uint8_t* b = archive_.pointer(desc + 0x28, &l) ? archive_.bytes(l + i, 1) : nullptr; return b && *b; };
    if (!(row.flags & kGroupNoAnim)) { p.anim = anim_of(4, 0); p.matanim = anim_of(8, 0); }
    p.loop = (row.flags & kGroupLoop) || loops(0);
    p.hold = (row.flags & kGroupHold) != 0;
    p.no_fog = (row.flags & kGroupNoFog) != 0;
    p.moves = (row.flags & kGroupMoves) != 0;
    p.rider = riders[ri];
    for (const StageAnimRow& s : kStageAnims) {
      if (s.stage != stage || s.group != g || s.joint >= p.model->joints().size()) continue;
      Part::Start st;   // each list is an array in tree order: the joint's own entry
      if (const uint32_t a = anim_of(4, s.anim)) st.anim = a + 0x14u * s.joint;
      if (const uint32_t a = anim_of(8, s.anim)) st.matanim = a + 0x0Cu * s.joint;
      st.joint = s.joint; st.alone = s.alone; st.hold = s.hold; st.loop = loops(s.anim);
      p.starts.push_back(st);
    }
    if (p.anim && p.loop && !p.hold && !p.moves && !p.timed && !(stage == 2 && g == 4)) groups_.push_back(g);   // (Fountain of Dreams' columns: column_runs)
    // The camera: the first group that has one.
    uint32_t cam = 0;
    if (archive_.pointer(desc + 0x10, &cam) && fov_ == 30.0f) {
      const float fov = f32of(archive_, cam + 0x30);
      if (fov > 1 && fov < 170) fov_ = fov;
    }
    for (const StageMaterialRow& m : kStageMaterials)
      if (m.stage == stage && m.group == g) p.model->set_material_flags(m.joint, m.set, m.clear);
    if (row.flags & kGroupShadowCheck) add_shadow_rule(*p.model, stage, g);
    p.mirror_only = stage == 2 && g == 2;   // grIzumi_801CCA64: GX link 2, which only the mirror draws
    parts_.push_back(std::move(p));
  }
  if (stage == 3) {
    // Pokemon Stadium's other grounds (grStadium_801D4548's datfiles): each file has its group at the
    // stage's own number; the water's has its windmill's two more (stageGObj7_8_OnInit).
    static constexpr struct { int kind; const char* name; } kGrounds[] = {{3, "GrPs1.dat"}, {4, "GrPs2.dat"}, {9, "GrPs3.dat"}, {6, "GrPs4.dat"}};
    for (const auto& gr : kGrounds) {
      if (match && std::none_of(match->grounds.begin(), match->grounds.end(), [&](const replay::StageEvent& e) { return e.kind == gr.kind; })) continue;
      auto a = std::make_unique<Archive>();
      std::vector<uint8_t> more;
      uint32_t h = 0, list = 0, n = 0;
      if (!files.disc_file(gr.name, more) || !a->load(std::move(more)) || !a->root("map_head", &h) || !a->pointer(h + 8, &list) || !a->u32(h + 0x0C, &n)) continue;
      std::vector<uint32_t> takers;
      uint32_t tl = 0, tn = 0;
      if (a->pointer(h + 0x28, &tl) && a->u32(h + 0x2C, &tn))
        for (uint32_t i = 0; i < tn && i < 256; ++i) { uint32_t m = 0; if (a->pointer(tl + 4 * i, &m)) takers.push_back(m); }
      uint32_t base = 0;
      for (int g : {gr.kind, 7, 8}) {
        uint32_t joint = 0;
        const uint32_t desc = list + 0x34u * (uint32_t)g;
        if ((g != gr.kind && gr.kind != 9) || (uint32_t)g >= n || !a->pointer(desc, &joint)) continue;
        Part p;
        p.group = g;
        p.archive = a.get();
        p.desc = desc;
        p.timed = p.moves = true;
        uint32_t fl = 0;
        const uint8_t* lb = a->pointer(desc + 0x28, &fl) ? a->bytes(fl, 1) : nullptr;
        p.loop = lb && *lb;
        p.ground = gr.kind;
        p.model = std::make_unique<HsdModel>();
        if (!p.model->load_at(canvas, *a, joint, base)) continue;
        base = p.model->base();
        p.model->set_shadow_receivers(takers);
        if (g == gr.kind) add_shadow_rule(*p.model, stage, g);
        parts_.push_back(std::move(p));
      }
      ground_files_.push_back(std::move(a));
    }
  }
  // Fountain of Dreams' stars (grIzumi_801CCB18): GrdIzumiStar_TopN_joint made as a ground object
  // of its own (no animation), drawn as points at size 18 (grIzumi_801CCB90) before the stage.
  if (stage == 2) {
    uint32_t joint = 0;
    if (archive_.root("GrdIzumiStar_TopN_joint", &joint)) {
      Part p;
      p.model = std::make_unique<HsdModel>();
      p.stars = true;
      if (p.model->load_at(canvas, archive_, joint, shared)) parts_.push_back(std::move(p));
    }
  }
  // Fountain of Dreams' side platforms: their starting heights (yakumono_param +0, +8), the column
  // (group 4) and its height at scale 1 (grIzumi_801CCBDC: its joint 2's height over its root).
  column_part_ = -1;
  for (FodSide& side : fod_) side = FodSide();
  if (stage == 2) {
    uint32_t yaku = 0;
    if (archive_.root("yakumono_param", &yaku)) { fod_[0].start = f32of(archive_, yaku); fod_[1].start = f32of(archive_, yaku + 8); }
    for (size_t i = 0; i < parts_.size(); ++i)
      if (parts_[i].group == 4) {
        column_part_ = (int)i;
        HsdModel& m = *parts_[i].model;
        m.reset_pose();
        m.compute();
        if (m.joints().size() > 2 && m.joints()[2].world.m[1][3] > 1.0f) column_height_ = m.joints()[2].world.m[1][3];
      }
  }
  // Fountain of Dreams' reflection: its picture (80x60 RGB565, white until drawn) in place of the
  // pool's dummy texture (GrdIzumi_cd_wt_GrdIzumiDummy1_1_image_desc, grIzumi_801CCD98).
  reflection_part_ = -1;
  pool_found_ = false;
  reflection_image_ = Texture();
  if (stage == 2) {
    for (size_t i = 0; i < parts_.size(); ++i) if (parts_[i].mirror_only) reflection_part_ = (int)i;
    uint32_t desc = 0, data = 0;
    if (archive_.root("GrdIzumi_cd_wt_GrdIzumiDummy1_1_image_desc", &desc) && archive_.pointer(desc, &data)) {
      std::vector<uint8_t> white((size_t)kReflectionW * kReflectionH * 2, 0xFF);
      const uint32_t at = canvas.upload_raw(white.data(), white.size());
      if (at) {
        reflection_image_.addr = at; reflection_image_.width = kReflectionW; reflection_image_.height = kReflectionH;
        reflection_image_.format = 4;
        for (Part& p : parts_) if (!p.mirror_only && p.model->set_projected_texture(data, reflection_image_) > 0) pool_found_ = true;
      }
    }
  }
  if (screen_part_ >= 0 && (size_t)screen_part_ < parts_.size() && !screen_.load(canvas, archive_, files)) screen_part_ = -1;
  if (stage == kBattlefield) {
    uint32_t yaku = 0;
    if (archive_.root("yakumono_param", &yaku)) { archive_.pointer(yaku, &bg_scripts_[0]); archive_.pointer(yaku + 4, &bg_scripts_[1]); }
  }
  // The lights: the light group's for the stage, "map_plit" for the fighters.
  light_set_.clear();
  fighter_light_set_.clear();
  uint32_t light_lists = 0;
  if (light_group >= 0 && archive_.pointer(groups + 0x34u * (uint32_t)light_group + 0x18, &light_lists)) load_light_set(light_lists, true, stage == kVenom, light_set_);
  uint32_t plit = 0;
  if (archive_.root("map_plit", &plit)) load_light_set(plit, false, stage == kFountain || stage == kVenom, fighter_light_set_);   // grIzumi_OnLoad, grVenom_80203DD0
  light_set_at(archive_, light_set_, 0.0f, lights_);
  light_set_at(archive_, fighter_light_set_, 0.0f, fighter_lights_);
  // The materials that take the fighters' shadows (map_head +0x28, count +0x2C: MObjDescs that
  // grDatFiles marks RENDER_SHADOW), and how dark a shadow is (grGroundParam +4, Ground_801C0508).
  {
    std::vector<uint32_t> takers;
    uint32_t list = 0, n = 0;
    if (archive_.pointer(head + 0x28, &list) && archive_.u32(head + 0x2C, &n))
      for (uint32_t i = 0; i < n && i < 256; ++i) { uint32_t m = 0; if (archive_.pointer(list + 4 * i, &m)) takers.push_back(m); }
    for (Part& p : parts_) if (!p.archive || p.archive == &archive_) p.model->set_shadow_receivers(takers);
    shadow_grey_ = 128;
    if (gp) { uint16_t g = 0; if (archive_.u16(gp + 4, &g)) shadow_grey_ = (int)(int16_t)g; }
  }
  // The marked points: each list names joints of a tree (by tree index) and the point each is.
  uint32_t lists = 0, n_lists = 0;
  if (archive_.pointer(head, &lists) && archive_.u32(head + 4, &n_lists)) {
    for (uint32_t i = 0; i < n_lists && i < 64; ++i) {
      const uint32_t e = lists + 0x0Cu * i;
      uint32_t root = 0, pairs = 0, n = 0;
      if (!archive_.pointer(e, &root) || !archive_.pointer(e + 4, &pairs) || !archive_.u32(e + 8, &n)) continue;
      // World positions of the tree's joints (bind pose), in tree order.
      std::vector<Mtx34> world;
      std::function<void(uint32_t, const Mtx34&)> walk = [&](uint32_t j, const Mtx34& parent) {
        for (int guard = 0; guard < 4096 && world.size() < 4096; ++guard) {
          float r[3], s[3], t[3];
          for (uint32_t k = 0; k < 3; ++k) { r[k] = f32of(archive_, j + 0x14 + 4 * k); s[k] = f32of(archive_, j + 0x20 + 4 * k); t[k] = f32of(archive_, j + 0x2C + 4 * k); }
          const Mtx34 m = parent * Mtx34::srt(s, r, t);
          world.push_back(m);
          uint32_t child = 0, next = 0;
          if (archive_.pointer(j + 8, &child)) walk(child, m);
          if (!archive_.pointer(j + 0x0C, &next)) break;
          j = next;
        }
      };
      walk(root, Mtx34());
      for (uint32_t k = 0; k < n && k < 512; ++k) {
        const uint8_t* b = archive_.bytes(pairs + 4 * k, 4);
        if (!b) break;
        const int index = (int16_t)(b[0] << 8 | b[1]), id = (int16_t)(b[2] << 8 | b[3]);
        if (index < 0 || (size_t)index >= world.size()) continue;
        points_[id] = {world[(size_t)index].m[0][3] * scale_, world[(size_t)index].m[1][3] * scale_, world[(size_t)index].m[2][3] * scale_};
      }
    }
  }
  // Corneria's points and its ground go with the ship, which starts 250 up (grCorneria_801DD674's base_y).
  if (stage == 7) {
    for (auto& p : points_) p.second[1] += kCorneriaShipY;
    for (auto& l : ledges_) l[1] += kCorneriaShipY;
    for (StageFloor& f : floors_) { f.y0 += kCorneriaShipY; f.y1 += kCorneriaShipY; }
  }
  // The camera: grGroundParam's settings (Ground_801C0800), the limits from the marked points
  // (Ground_801C39C0) and the blast zones (0x97, 0x98), relative to the centre.
  if (gp && archive_.bytes(gp, 0x6C)) {
    const uint8_t* b = archive_.bytes(gp, 0x6C);
    auto s16 = [&](uint32_t o) { return (float)(int16_t)(b[o] << 8 | b[o + 1]); };
    auto s32 = [&](uint32_t o) { return (float)(int32_t)((uint32_t)b[o] << 24 | (uint32_t)b[o + 1] << 16 | (uint32_t)b[o + 2] << 8 | b[o + 3]); };
    auto f = [&](uint32_t o) { return f32of(archive_, gp + o); };
    camera_.fov = s16(0x08);
    camera_.min_distance = s32(0x0C);
    camera_.max_distance = s32(0x10);
    camera_.pan = s32(0x14);
    camera_.turn_y = f(0x18);
    camera_.turn_x = f(0x1C);
    camera_.track_ratio = f(0x20);
    camera_.fixed_zoom = f(0x24);
    camera_.smooth = f(0x28);
    if (const uint8_t* mc = archive_.bytes(gp + 0xB8, 36))
      for (int i = 0; i < 9; ++i) for (int k = 0; k < 4; ++k) camera_.magnify[i][k] = mc[4 * i + k];
  }
  // Without all three (Pokemon Stadium marks no centre), the game falls back to its built-in range
  // for the stage ("use dummy CamRange"): for the legal stages that is StageCamera's default.
  float c[3], a[3], z[3];
  if (point(0x95, a) && point(0x96, z) && point(0x94, c)) {
    camera_.centre[0] = c[0];
    camera_.centre[1] = c[1];
    camera_.left = std::min(a[0], z[0]) - c[0];
    camera_.right = std::max(a[0], z[0]) - c[0];
    camera_.bottom = std::min(a[1], z[1]) - c[1];
    camera_.top = std::max(a[1], z[1]) - c[1];
  }
  // The fog: the marked group's, or none when it has none (Battlefield's: black behind, no fog).
  uint32_t fd = 0, type = 0, col = 0;
  if (fog_group >= 0 && archive_.pointer(groups + 0x34u * (uint32_t)fog_group + 0x1C, &fd) && archive_.u32(fd, &type) && archive_.u32(fd + 0x10, &col)) {
    const float scale = gp ? f32of(archive_, gp) : 1.0f;
    fog_.type = (int)type;
    fog_.start = f32of(archive_, fd + 8) * scale;
    fog_.end = f32of(archive_, fd + 12) * scale;
    fog_.color[0] = (uint8_t)(col >> 24); fog_.color[1] = (uint8_t)(col >> 16); fog_.color[2] = (uint8_t)(col >> 8);
  }
  std::memcpy(fog_start_, fog_.color, 3);
  fog_type_ = fog_.type;
  if (point(0x97, a) && point(0x98, z)) {
    camera_.blast_left = std::min(a[0], z[0]) - camera_.centre[0];
    camera_.blast_right = std::max(a[0], z[0]) - camera_.centre[0];
    camera_.blast_bottom = std::min(a[1], z[1]) - camera_.centre[1];
    camera_.blast_top = std::max(a[1], z[1]) - camera_.centre[1];
  }
  update(0);
  return !parts_.empty();
}

// A replay from before Slippi 3.18 does not say how high Fountain of Dreams' side platforms are, but the fighters standing
// on them do: a side's floor is line 0 (left) or 1 (right), 1.5 over the platform's height, times the stage's scale.
// Between one sighting and the next the platform waits, then moves at the game's speed (yakumono_param +0x28 up, +0x2C
// down) to be there in time: when it really moved, and any move nobody stood on, is not known.
void StageModel::fod_heights_from_fighters(const replay::Frames& frames) {
  uint32_t yaku = 0;
  if (!archive_.root("yakumono_param", &yaku) || scale_ <= 0.0f) return;
  const float up = f32of(archive_, yaku + 0x28), down = f32of(archive_, yaku + 0x2C);
  if (up <= 0.0f || down <= 0.0f) return;
  std::map<int32_t, float> seen[2];
  for (int who = 0; who < 8; ++who)
    for (size_t i = 0; i < frames.fighters[who / 2][who % 2].size(); ++i) {
      const replay::FighterFrame& x = frames.fighters[who / 2][who % 2][i];
      if (x.have && !x.airborne && x.action > 0x0D && (x.ground == 0 || x.ground == 1))
        seen[x.ground][frames.first + (int32_t)i] = x.y / scale_ - 1.5f;
    }
  for (int k = 0; k < 2; ++k) {
    FodSide& side = fod_[k];
    float h = side.start;
    int32_t at = first_frame_;
    for (const auto& [f, y] : seen[k]) {
      const float way = y - h, step = way > 0.0f ? up : down;
      if (std::fabs(way) > 0.01f) {
        const int32_t n = std::max<int32_t>(1, std::min<int32_t>((int32_t)std::ceil(std::fabs(way) / step - 0.01f), f - at));
        for (int32_t g = f - n + 1; g < f; ++g) side.heights.emplace_back(g, h + way * (float)(g - (f - n)) / (float)n);
        side.heights.emplace_back(f, y);
        h = y;
      }
      at = f;
    }
  }
}

void StageModel::set_match(const replay::Frames* frames, int timer_seconds, const int characters[4], StadiumScreen::ScreenPos pos) {
  first_frame_ = frames ? frames->first : 0;
  bg_changes_ = frames && id_ == kBattlefield ? battlefield_changes(*frames, frames->last) : std::vector<BgChange>();
  for (FodSide& side : fod_) side.heights.clear();
  if (frames && id_ == 2)
    for (const replay::FodPlatform& e : frames->fod_platforms)   // Slippi's 0 is the right one (the game's side 1)
      if (e.platform <= 1) fod_[e.platform == 0 ? 1 : 0].heights.emplace_back(e.frame, e.height);
  if (frames && id_ == 2 && frames->fod_platforms.empty()) fod_heights_from_fighters(*frames);
  screen_.set_match(frames, timer_seconds, characters, std::move(pos));
  match_ = frames;
  planned_ = (size_t)-1;
  fod_taken_ = frames ? frames->last : INT32_MIN;
  plan();
}

// A platform of Fountain of Dreams' under the water (it reached -1).
static bool fod_sunk(float height) { return std::fabs(height + 1.0f) < 0.001f; }

bool StageModel::follow_live(int32_t last) {
  if (!match_) return false;
  bool changed = false;
  if (id_ == kBattlefield) {
    std::vector<BgChange> now = battlefield_changes(*match_, last);
    changed = now.size() != bg_changes_.size() || (!now.empty() && now.back().next != bg_changes_.back().next);
    if (changed) bg_changes_ = std::move(now);
  }
  if (id_ == 2) {   // those of the frames since the last time (the ones after `last` may still be played again)
    const auto& all = match_->fod_platforms;
    size_t i = all.size();
    while (i > 0 && all[i - 1].frame > fod_taken_) --i;
    for (; i < all.size() && all[i].frame <= last; ++i)
      if (all[i].platform <= 1) {
        fod_[all[i].platform == 0 ? 1 : 0].heights.emplace_back(all[i].frame, all[i].height);
        changed = changed || fod_sunk(all[i].height);   // its column goes or comes back
      }
    fod_taken_ = last;
  }
  const size_t before = planned_;
  plan();
  return changed || planned_ != before;
}

uint32_t StageModel::nth_anim(const Part& p, uint32_t list_at, int n, int joint) const {
  uint32_t l = 0, a = 0;   // each animation is an array in tree order: the joint's own entry
  if (!p.archive || !p.archive->pointer(p.desc + list_at, &l) || !p.archive->pointer(l + 4u * (uint32_t)n, &a)) return 0;
  return a + (list_at == 4 ? 0x14u : 0x0Cu) * (uint32_t)joint;
}

float StageModel::anim_end(const Part& p, int n, int joint) const {
  const uint32_t a = nth_anim(p, 4, n, joint);
  uint32_t aobj = 0;
  return a && p.archive->pointer(a + 8, &aobj) ? f32of(*p.archive, aobj + 4) : 0.0f;
}

StageModel::Part* StageModel::part_of(int group, int ground) {
  for (Part& p : parts_) if (p.group == group && p.ground == ground) return &p;
  return nullptr;
}

void StageModel::plan() {
  const size_t events = match_ ? match_->stage_changes : 0;
  if (events == planned_) return;
  planned_ = events;
  loop_quakes_.clear();
  fog_fades_.clear(); fog_off_.clear();
  code_runs_.clear();
  for (Part& p : parts_) { p.clips.clear(); p.there.clear(); p.overlays.clear(); }
  if (id_ == 2 || id_ == 8) plan_effects();
  if (id_ == 3) plan_stadium();
  if (id_ == 28) plan_dream_land();
  if (id_ == 32) plan_final_destination();
}

// An effect the stage's code starts (EmitterRun::effect): what every one of them has.
static StageModel::EmitterRun code_effect(int effect, StageModel::EmitterRun::How how, int32_t from, int32_t until) {
  StageModel::EmitterRun r;
  r.effect = effect; r.how = how; r.from = from; r.until = until;
  return r;
}

// The ones that are there the whole match: Fountain of Dreams' spray and mist (grIzumi_801CC..., as the pool is
// made) and the puffs of Yoshi's Story's cloud (group 2, its joint 1).
void StageModel::plan_effects() {
  using R = EmitterRun;
  if (id_ == 2) {
    code_runs_.push_back(code_effect(0x7534, R::AtPlace, first_frame_ - 1, INT32_MAX));
    R mist = code_effect(0x7536, R::AtPlace, first_frame_ - 1, INT32_MAX);
    mist.place[1] = 1.0f * scale_; mist.place[2] = -27.0f * scale_;
    code_runs_.push_back(mist);
  }
  if (const Part* p = id_ == 8 ? part_of(2) : nullptr) {
    R puffs = code_effect(0x2C, R::Puffs, first_frame_, INT32_MAX);
    puffs.group = 2; puffs.joint = 1; puffs.anim = p->anim; puffs.loop = p->loop;
    code_runs_.push_back(puffs);
  }
}

// Final Destination's background (gr/grlast.c, grLast_8021B920's steps): five groups, each with one
// animation that runs over and over on what is under its joint 1, and one a step on joint 1 itself, which
// shows it, moves it past and hides it. Its clock runs from "GO". The frames were checked against a state
// log to the seventh step. The colours the last part flashes and the swing of group 7 are random numbers
// the replay does not carry: left out.
void StageModel::plan_final_destination() {
  static constexpr int kSky[5] = {4, 5, 6, 7, 8}, kUnder[5] = {0, 4, 6, 8, 10};
  Part* sky[5];
  for (int i = 0; i < 5; ++i) {
    sky[i] = part_of(kSky[i]);
    if (!sky[i]) return;
  }
  Part* tunnel = part_of(9);
  auto clip = [&](Part& p, int32_t from, int joint, int n, bool alone, int runs, float still = -1) {
    Part::Clip c;
    c.from = from; c.joint = joint; c.alone = alone; c.runs = runs; c.still = still;
    c.anim = nth_anim(p, 4, n, joint);
    c.matanim = nth_anim(p, 8, n, joint);
    p.clips.push_back(c);
  };
  auto step = [&](int32_t from, int n) { for (Part* p : sky) clip(*p, from, 1, n, true, 2); };
  auto longest = [&](int n) { float e = 0; for (Part* p : sky) e = std::max(e, anim_end(*p, n, 1)); return (int32_t)e; };
  auto script = [&](int n) { uint32_t yaku = 0, s = 0; return archive_.root("yakumono_param", &yaku) && archive_.pointer(yaku + 4u * (uint32_t)n, &s) ? s : 0u; };
  auto script_length = [&](uint32_t s) {
    if (!s) return 0;
    ColAnimTable table;
    table.archive = &archive_;
    table.table = s;
    ColAnim o;
    o.start_script(s);
    int k = 0;
    while (k < 3600 && !o.step(table, nullptr)) ++k;
    return k;
  };
  // An animation started on a joint (grAnime_801C7C1C) shows its frame 0 the frame after it is started: the
  // steps below are those frames.
  constexpr int32_t kWait = 1802;
  int32_t born = first_frame_;
  auto make = [&](int32_t at, int32_t light) {   // `light`: when joint 0x10's own starts, which is step 1's (the others are step 17's too)
    for (int i = 0; i < 5; ++i) clip(*sky[i], at, 2, kUnder[i], false, 0);
    step(at, 0);
    clip(*sky[0], light, 0x10, 0, true, 0);
  };
  make(born, born);
  // A skin with fewer animations keeps the first step.
  if (longest(1) <= 0 || longest(9) <= 0) return;
  int32_t lit = born;
  int32_t s = first_frame_ + 84 + kWait;   // step 2: the clock starts on "GO" (frame -39)
  for (int cycle = 0; cycle < 4; ++cycle) {
    clip(*sky[0], s, 0x10, 0, true, 0, (float)(s - lit));
    step(s, 1);
    s += longest(1) + 1; step(s, 2);           // 3
    s += 1; step(s, 3);                        // 4
    s += longest(3) + 1; step(s, 4);           // 5
    s += kWait; step(s, 5);                    // 6
    s += longest(5) + 1; step(s, 6);           // 7
    s += kWait; step(s, 7);                    // 8
    s += longest(7) + 1; step(s, 8);           // 9
    // Step 9 also starts an effect where group 7's joint 5 is, until step 10.
    EmitterRun shine = code_effect(0x7531, EmitterRun::AtJoint, s - 1, 0);
    shine.group = 7; shine.joint = 5; shine.anim = nth_anim(*sky[3], 4, 8); shine.loop = true;
    s += kWait;
    const int32_t loop = std::max<int32_t>(101, (int32_t)anim_end(*sky[3], 8, 2));
    while ((s - 1 - born) % loop != 100) ++s;  // 10: the light in group 7 stops, the sky turns to day
    fog_fades_.push_back({s - 1, 120, {0xAA, 0xCA, 0xFF}});
    shine.until = s - 1;
    code_runs_.push_back(shine);
    clip(*sky[3], s, 5, 8, true, 0, 100.0f);
    const int32_t shake = s;
    while ((s - 1 - born) % loop != 0) ++s;
    step(s, 9);                                // 11
    const int32_t over = s + longest(9) + 1;
    loop_quakes_.push_back({shake, over - 2});
    s = over; step(s, 10);                     // 12
    s += kWait;                                // 13: into white
    const uint32_t out = script(0), in9 = script(1), out9 = script(2), in = script(3);
    fog_fades_.push_back({s - 1, 120, {0xC8, 0xC8, 0xC8}});
    for (Part* p : sky) p->overlays.push_back({s - 1, out});
    s += std::max(120, script_length(out));    // 14: the tunnel
    fog_fades_.push_back({s - 1, 60, {0, 0, 0}});
    // (What is made or taken away as a step begins shows a frame before a step's animations.)
    for (Part* p : sky) p->there.push_back({born, s - 1});
    const int32_t from9 = s - 1;
    s += script_length(in9) - 1 + kWait;       // 15, 16: out of it
    fog_fades_.push_back({s - 1, 60, {0, 0, 0}});
    const int32_t out_at = s - 1;
    s += std::max(60, script_length(out9));    // 17: the start again
    if (tunnel) {
      clip(*tunnel, from9 + 1, 0, 0, false, 1);
      tunnel->there.push_back({from9, s - 1});
      tunnel->overlays.push_back({from9, in9});
      tunnel->overlays.push_back({out_at, out9});
    }
    born = s;
    fog_off_.push_back({from9, born - 1});
    make(born, born + script_length(in) - 1);
    for (Part* p : sky) p->overlays.push_back({s - 1, in});
    lit = born + script_length(in) - 1;
    s += script_length(in) - 1 + kWait;            // 1, 2
  }
  for (Part* p : sky) p->there.push_back({born, INT32_MAX});
}

std::array<std::array<float, 4>, 2> StageModel::tree_winds() const {
  std::array<std::array<float, 4>, 2> out{};
  uint32_t yaku = 0;
  if (id_ != 28 || !archive_.root("yakumono_param", &yaku)) return out;
  static constexpr uint32_t kAt[2][4] = {{0x20, 0x24, 0x1C, 0x28}, {0x14, 0x24, 0x18, 0x28}};
  for (size_t side = 0; side < 2; ++side) for (size_t k = 0; k < 4; ++k) out[side][k] = f32of(archive_, yaku + kAt[side][k]);
  return out;
}

// Dream Land's tree (gr/groldpupupu.c, grOldPupupu_802113E0): group 7 the tree, 1 its wind, 6 the flowers.
// The replay has when each wind blows and which way: the wind starts 45 frames into the blowing animation,
// which a turn comes before when the tree faced the other way. Checked against a state log's every blow.
// Between them it blinks (anim 0 / 4) every 180 to 360 frames, drawn at random: every 270 here.
void StageModel::plan_dream_land() {
  Part *tree = part_of(7), *wind = part_of(1), *flowers = part_of(6);
  if (!tree) return;
  auto clip = [&](Part* p, int32_t from, int n) {
    if (!p) return;
    Part::Clip c;
    c.from = from; c.runs = 2;
    c.anim = nth_anim(*p, 4, n);
    c.matanim = nth_anim(*p, 8, n);
    p->clips.push_back(c);
  };
  auto length = [&](int n) { return (int32_t)anim_end(*tree, n, 1); };
  static constexpr int kIdle[2] = {4, 0}, kBlow[2] = {5, 1}, kTurn[2] = {2, 3};
  int side = 1;
  int32_t idle = first_frame_ - 1;
  auto idle_until = [&](int32_t to) {
    for (; idle < to; idle += length(kIdle[side]) + 270) { clip(tree, idle, kIdle[side]); clip(wind, idle, kIdle[side]); }
  };
  if (match_)
    for (const replay::StageEvent& e : match_->wind) {
      if (e.what != 1 && e.what != 2) continue;
      const int to = e.what - 1;
      const int32_t blow = e.frame - 45, turn = to != side ? blow - length(kTurn[to]) - 1 : blow;
      idle_until(turn);
      side = to;
      if (turn != blow) { clip(tree, turn, kTurn[side]); clip(wind, turn, kTurn[side]); }
      clip(tree, blow, kBlow[side]); clip(wind, blow, kBlow[side]);
      clip(flowers, blow - 1, side == 0 ? 1 : 0);
      loop_quakes_.push_back({blow + 45, blow + 318});
      idle = blow + length(kBlow[side]) + 1;
    }
  idle_until(first_frame_ + 60000);
}

// Pokemon Stadium's grounds (grStadium_801D4548): the old one is there until the new one has risen.
void StageModel::plan_stadium() {
  for (Part& p : parts_) {
    if (!p.ground) continue;
    int32_t from = p.ground == 5 ? first_frame_ - 1 : INT32_MAX;
    auto start = [&](int32_t at) {
      from = at;
      Part::Clip c;
      c.from = at;
      c.anim = nth_anim(p, 4, 0);
      c.matanim = nth_anim(p, 8, 0);
      c.runs = p.loop ? 1 : 0;
      p.clips.push_back(c);
    };
    if (from != INT32_MAX) start(from);
    if (match_)
      for (const replay::StageEvent& e : match_->grounds) {
        if (e.what == 5 && e.kind == p.ground) start(e.frame);
        if (e.what == 6 && e.kind != p.ground && from != INT32_MAX) { p.there.push_back({from, e.frame}); from = INT32_MAX; }
      }
    if (from != INT32_MAX) p.there.push_back({from, INT32_MAX});
    // What each ground's code starts as it is made: the fire's embers, the water's spray, the rock's.
    using R = EmitterRun;
    for (const auto& t : p.there) {
      auto add = [&](int effect, R::How how, int joint, bool clear) {
        if ((size_t)joint >= p.model->joints().size()) return;
        R r = code_effect(effect, how, t.first, t.second);
        r.group = p.group; r.joint = joint; r.clear = clear;
        r.anim = nth_anim(p, 4, 0); r.loop = p.loop;
        r.archive = p.archive;
        if (!p.archive->pointer(p.desc, &r.model)) return;
        r.put = [this, ground = p.ground, group = p.group](HsdModel& m, int32_t now) { m.compute(ground_root(ground, group, now)); };
        code_runs_.push_back(std::move(r));
      };
      if (p.group == 6) add(0x7546, R::AtPlace, 0, false);
      if (p.group == 9) add(0x7544, R::AtPlace, 0, true);
      if (p.group == 3) {
        static constexpr int kOn[] = {0x753F, 0x7549, 0x7549, 0x753F, 0x753F, 0x7549, 0x753F};
        for (int k = 0; k < 7; ++k) add(kOn[k], R::OnJoint, 0x13 + k, true);
      }
    }
    if (p.there.empty()) p.there.push_back({INT32_MAX, INT32_MAX});
  }
  int32_t from = INT32_MAX;
  if (match_)
    for (const replay::StageEvent& e : match_->grounds) {
      if (e.what == 4) from = e.frame + 1;
      if (e.what == 6 && from != INT32_MAX) {
        loop_quakes_.push_back({from, e.frame});
        code_runs_.push_back(code_effect(0x7548, EmitterRun::Around, from, e.frame));
        from = INT32_MAX;
      }
    }
  if (from != INT32_MAX) code_runs_.push_back(code_effect(0x7548, EmitterRun::Around, from, INT32_MAX));   // still changing
}

// A timed group at `now` (and `part` of a frame): what is on it by then.
void StageModel::pose_clips(Part& p, int32_t now, float part) const {
  int32_t since = INT32_MIN;
  if (!p.there.empty()) {
    p.shown = false;
    for (const auto& t : p.there) if (now >= t.first && now < t.second) { p.shown = true; since = t.first; }
  }
  if (!p.shown) return;
  for (size_t i = 0; i < p.clips.size(); ++i) {
    const Part::Clip& c = p.clips[i];
    if (c.from > now) break;
    if (c.from < since) continue;
    int32_t next = now;   // another started on the same joint since
    bool over = false;
    for (size_t k = i + 1; k < p.clips.size() && p.clips[k].from <= now && !over; ++k) over = p.clips[k].joint == c.joint && p.clips[k].alone == c.alone;
    // A whole group is put back at rest as its animation starts; a single joint keeps what its last one left
    // it (Final Destination's groups stay shown by an animation that does not say).
    if (over && !c.alone) continue;
    if (over) for (size_t k = i + 1; k < p.clips.size(); ++k) if (p.clips[k].joint == c.joint && p.clips[k].alone) { next = p.clips[k].from; break; }
    float t = c.still >= 0 ? c.still : (float)(next - c.from) + (over ? 0.0f : part);
    if (c.runs == 2) {   // its AObjs say loop (Final Destination's), the stage's code says once: kept at its end
      float end = 0;
      for (int j = c.joint; j < (int)p.model->joints().size(); ++j) {
        uint32_t aobj = 0;
        if (c.anim && p.archive->pointer(c.anim + 0x14u * (uint32_t)(j - c.joint) + 8, &aobj)) { end = f32of(*p.archive, aobj + 4); break; }
        if (c.alone) break;
      }
      if (end > 0) t = std::min(t, end - 0.001f);
    }
    if (c.anim) apply_anim_joint(*p.archive, c.anim, t, *p.model, c.runs == 1, (size_t)c.joint, false, !c.alone);
    if (c.matanim) p.model->apply_texture_animation(*p.archive, c.matanim, t, c.runs == 1, (size_t)c.joint, false, !c.alone);
  }
  uint32_t script = 0;
  int32_t at = 0;
  for (const auto& o : p.overlays) if (o.first <= now) { script = o.second; at = o.first; }
  overlay_at(p, script, now - at + 1);   // (stepped once as it is set)
}

// A colour script started on a group (grMaterial_801C9604) and stepped `since` frames more.
void StageModel::overlay_at(Part& p, uint32_t script, int32_t since) const {
  if (!script) return;
  ColAnimTable table;
  table.archive = &archive_;
  table.table = script;
  ColAnim overlay;
  overlay.start_script(script);
  bool over = false;
  for (int32_t k = 0; k <= since && !over && k < 3600; ++k) over = overlay.step(table, nullptr);
  if (over || !overlay.color_on) return;
  ColorOverlay3D o;
  o.color = true;
  std::memcpy(o.rgba, overlay.color, 4);
  p.model->set_color_overlay(&o);
}

std::vector<StageModel::EmitterRun> StageModel::emitter_runs() const {
  std::vector<EmitterRun> out = code_runs_;
  column_runs(out);
  for (const Part& p : parts_) {
    if (!p.timed) continue;
    for (size_t i = 0; i < p.clips.size(); ++i) {
      const Part::Clip& c = p.clips[i];
      if (!c.anim || c.still >= 0) continue;
      EmitterRun r;
      if (p.archive != &archive_) {   // one of Pokemon Stadium's other grounds
        r.archive = p.archive;
        if (!p.archive->pointer(p.desc, &r.model)) continue;
        r.put = [this, ground = p.ground, group = p.group](HsdModel& m, int32_t now) { m.compute(ground_root(ground, group, now)); };
      }
      r.ends = id_ == 32 && p.group == 4 && c.joint == 0x10;   // Final Destination's step 2
      r.group = p.group; r.anim = c.anim; r.joint = c.joint; r.alone = c.alone; r.loop = c.runs != 2; r.from = c.from; r.until = INT32_MAX;
      for (size_t k = i + 1; k < p.clips.size(); ++k) if (p.clips[k].joint == c.joint && p.clips[k].alone == c.alone) { r.until = p.clips[k].from; break; }
      for (const auto& t : p.there) if (c.from >= t.first && c.from < t.second) r.until = std::min(r.until, t.second);
      out.push_back(r);
    }
  }
  return out;
}

void StageModel::update(float frame) {
  light_set_at(archive_, light_set_, frame + 1.0f, lights_);   // a frame in by the first one, as the models are
  light_set_at(archive_, fighter_light_set_, frame, fighter_lights_);
  // Pokemon Stadium's screen: its mode at this match frame.
  if (screen_part_ >= 0 && screen_.loaded()) screen_.update(first_frame_ + (int32_t)std::floor(frame));
  const int32_t now = first_frame_ + (int32_t)std::floor(frame);
  now_ = now;
  plan();   // live: its events come in as it is played
  if (!fog_off_.empty()) {
    fog_.type = fog_type_;
    for (const auto& [from, to] : fog_off_) if (now >= from && now < to) fog_.type = 0;
  }
  if (!fog_fades_.empty()) {
    float c[3] = {(float)fog_start_[0], (float)fog_start_[1], (float)fog_start_[2]};
    for (const FogFade& f : fog_fades_) {
      if (f.from > now) break;
      const float part = std::min(1.0f, (float)(now - f.from) / (float)f.frames);
      for (int k = 0; k < 3; ++k) c[k] += ((float)f.color[k] - c[k]) * part;
    }
    for (int k = 0; k < 3; ++k) fog_.color[k] = (uint8_t)c[k];
  }
  if (column_part_ >= 0) fod_platforms_at(now, frame);
  for (size_t pi = 0; pi < parts_.size(); ++pi) {
    Part& p = parts_[pi];
    p.model->reset_pose();
    for (auto& j : p.model->joints()) j.hidden = (j.flags & (1u << 4)) != 0;
    // Its animation's frame: the first is played before the replay's first frame, which shows the one after it
    // (state logs: every joint of the animated groups of all six legal stages).
    float at = frame + 1.0f;
    p.shown = true;
    p.model->set_color_overlay(nullptr);
    if (id_ == kBattlefield) {
      if (p.group == 3) {
        // The controller: hidden (grBattle_BG_Callback0) but from the frame after it starts, its
        // animation run from where it started; the animation's last frame hides its one mesh
        // again as the new background is made (state logs), before the game hides the whole of it.
        p.shown = false;
        for (const BgChange& c : bg_changes_)
          if (now > c.start && now < c.pick) { p.shown = true; at = (float)(now - c.start); }
      } else if (p.group == 1 || p.group == 2 || p.group == 4) {
        // A background: the first is there from the start; the others from the frame a change
        // makes them (their animation from its start then) until the next one's takes them away.
        // While both are there each has its overlay: its script started and stepped once as it is
        // set (grMaterial_801C9604), then a step a frame.
        p.shown = p.group == 1;
        int script = -1;
        int32_t since = 0;
        for (const BgChange& c : bg_changes_) {
          if (now < c.pick || c.next == c.prev) break;
          if (c.next == p.group) { p.shown = true; at = (float)(now - c.pick); script = now < c.remove ? 0 : -1; since = now - c.pick; }
          else if (c.prev == p.group) { p.shown = now < c.remove; script = p.shown ? 1 : -1; since = now - c.pick; }
        }
        if (p.shown && script >= 0) overlay_at(p, bg_scripts_[script], since);
      }
    }
    if (id_ == 32 && p.group == 7 && p.model->pose().size() > 5)   // grLast_8021AC30
      for (float& v : p.model->pose()[5].scale) v = 1.0f;
    if (p.timed) pose_clips(p, now, frame - std::floor(frame));
    if (!p.shown) continue;
    if ((int)pi == column_part_) continue;   // posed once for each side as it is drawn (pose_column)
    if (p.anim && !p.timed) apply_anim_joint(archive_, p.anim, p.hold ? 0.0f : p.late ? at - 1.0f : at, *p.model, p.loop);
    if (p.matanim && !p.timed) p.model->apply_texture_animation(archive_, p.matanim, p.hold ? 0.0f : p.late ? at - 1.0f : at, p.loop);
    for (const Part::Start& s : p.starts) {
      const float t = s.hold ? 0.0f : at - 1.0f;   // started on a joint: its first frame shows a frame later
      if (s.anim) apply_anim_joint(archive_, s.anim, t, *p.model, s.loop, (size_t)s.joint, false, !s.alone);
      if (s.matanim) p.model->apply_texture_animation(archive_, s.matanim, t, s.loop, (size_t)s.joint, false, !s.alone);
    }
    for (const StageJointRow& r : kStageJoints) {
      if (r.stage != id_ || r.group != p.group) continue;
      auto& js = p.model->joints();
      for (size_t j = r.joint; j < js.size(); ++j) {
        int k = (int)j;
        while (k > (int)r.joint) k = js[(size_t)k].parent;
        if (k != (int)r.joint) break;   // past what is under it (tree order)
        js[j].hidden = r.hidden;
        if (!r.below) break;
      }
    }
    for (const StageHeightRow& r : kStageHeights) {
      if (r.stage != id_ || r.group != p.group || r.joint >= p.model->pose().size()) continue;
      uint32_t yaku = 0;
      p.model->pose()[r.joint].pos[1] = r.param && archive_.root("yakumono_param", &yaku) ? f32of(archive_, yaku + r.param) : r.y;
    }
    if (acid_set_ && id_ == 6 && p.group == 8 && !p.model->pose().empty()) p.model->pose()[0].pos[1] = 55.0f + acid_;
    if (p.moves) continue;   // posed; place_groups puts it in its place
    if (column_part_ >= 0 && p.group == 3) {
      // The platforms (grIzumi_801CC358): joint 1 the left, 2 the right, at their heights; a sunk
      // one 1 under its column's root (state 3).
      auto& pose = p.model->pose();
      for (int side = 0; side < 2; ++side)
        if ((size_t)(1 + side) < pose.size())
          pose[(size_t)(1 + side)].pos[1] = fod_[side].hidden ? fod_[side].base[1] - 1.0f : fod_[side].height;
    }
    if (p.mirror_only && p.model->pose().size() > 3) {
      // The mirrored platforms (grIzumi_801CC0D4): its joints 2 and 3 where the platforms were a frame ago, hidden
      // under the water.
      auto& js = p.model->joints();
      for (int side = 0; side < 2; ++side) {
        const int top = 2 + side;
        p.model->pose()[(size_t)top].pos[1] = fod_[side].before;
        for (size_t j = (size_t)top; j < js.size(); ++j)
          for (int k = (int)j; k >= top; k = js[(size_t)k].parent)
            if (k == top) { js[j].hidden = fod_[side].before < 0.0f; break; }
      }
    }
    if ((int)pi == screen_part_) {
      // grStadium_801D1EF8: joints 2..9 shown as the mode says; joint 2's texture is the image the
      // mode makes (grStadium_801D3138 finds it by the dummy image desc), lit by its vertices for
      // text, a constant tint for the picture copies (grStadium_801D21E4).
      auto& js = p.model->joints();
      const uint32_t shown = screen_.shown_joints();
      for (int j = 2; j <= 9 && (size_t)j < js.size(); ++j) js[(size_t)j].hidden = !(shown & (1u << j));
      p.model->set_texture_image(2, 0, screen_.surface());
      if (screen_.picture()) p.model->set_material_mode(2, 1u, 2u, screen_.picture_tint());
      else p.model->set_material_mode(2, 2u, 1u, nullptr);
    }
    // Under the stage's scaling joint: each top joint's place and size scaled.
    if (scale_ != 1.0f) {
      auto& pose = p.model->pose();
      const auto& joints = p.model->joints();
      for (size_t j = 0; j < pose.size() && j < joints.size(); ++j) {
        if (joints[j].parent >= 0) continue;
        for (int k = 0; k < 3; ++k) { pose[j].pos[k] *= scale_; pose[j].scale[k] *= scale_; }
      }
    }
    p.model->compute();
  }
  place_groups();
}

// The groups the stage's code moves: each one's own top joint (the stage's scale, unless said) at its place.
void StageModel::place_groups() {
  uint32_t yaku = 0;
  archive_.root("yakumono_param", &yaku);
  auto param = [&](uint32_t at) { return yaku ? f32of(archive_, yaku + at) : 0.0f; };
  auto part = [&](int group) -> Part* { for (Part& p : parts_) if (p.group == group) return &p; return nullptr; };
  auto at = [&](float x, float y, float z, float size) {
    const float s[3] = {size, size, size}, r[3] = {0, 0, 0}, t[3] = {x, y, z};
    return Mtx34::srt(s, r, t);
  };
  // Rainbow Cruise (grRCruise_801FFADC): group 3's course has the camera's joint (2) and what it looks at
  // (3); where that line meets the plane of the match goes to the middle of the camera's limits.
  float scroll[3] = {0, 0, 0};
  if (id_ == 11)
    if (Part* p = part(3)) {
      p->model->compute(at(0, 0, 0, scale_));
      const auto& js = p->model->joints();
      if (js.size() > 3) {
        const auto& cam = js[2].world.m;
        const auto& look = js[3].world.m;
        const float dz = look[2][3] - cam[2][3];
        if (std::fabs(dz) > 1e-4f)
          for (int k = 0; k < 2; ++k)
            scroll[k] = -((cam[k][3] - (look[k][3] - cam[k][3]) * (cam[2][3] / dz)) - camera_.centre[k] + (k ? 10.0f : 0.0f)) + camera_.centre[k];
      }
    }
  for (Part& p : parts_) {
    if (!p.moves || !p.shown) continue;
    Mtx34 root = at(0, 0, 0, scale_);
    switch (id_) {
      case 3: root = ground_place(p); break;
      case 7: root = at(0, kCorneriaShipY, 0, scale_); break;   // Corneria: the ship's first place (it drifts at random from it)
      case 11: root = at(scroll[0], scroll[1], p.group == 3 ? -350.0f * scale_ : 0.0f, scale_); break;
      case 13: root = at(param(0x4C) + param(0x54), param(0x50), 0, scale_ * param(0x68)); break;   // Great Bay's turtle
      case 23: {   // Poke Floats: on its joint of group 4, and hidden with it (stageGObj2_GObjProc)
        Part* path = part(4);
        const size_t j = (size_t)(p.rider + 1);
        if (!path || p.rider < 0 || j >= path->model->pose().size()) break;
        const HsdModel::Srt& s = path->model->pose()[j];
        root = Mtx34::srt(s.scale, s.rot, s.pos);
        p.shown = !path->model->joints()[j].hidden;
        break;
      }
      case 24:   // Big Blue: the Falcon Flyer, and the road
        root = p.group == 31 ? at(param(0x134), param(0x138), param(0x13C), param(0x140)) : at(0, param(0xCC), 0, scale_);
        break;
      case 27: root = at(0, 0, 1.0f, scale_); break;   // Flat Zone
      default: break;
    }
    p.model->compute(root);
  }
}

bool StageModel::camera_subject(int32_t frame, float& x, float& y, float box[4]) const {
  if (id_ != 3) return false;
  x = 0; y = 30.0f * scale_;
  box[0] = -25.0f * scale_; box[1] = 25.0f * scale_; box[2] = 10.0f * scale_; box[3] = -10.0f * scale_;
  uint32_t yaku = 0, w = 0;
  if (!match_ || !archive_.root("yakumono_param", &yaku)) return false;
  archive_.u32(yaku + 0x28, &w);
  bool on = false;
  for (const replay::StageEvent& e : match_->grounds)
    if (e.what == 3 && frame >= e.frame && frame < e.frame + (int32_t)std::min(w, 3600u) + 2) on = true;
  return on;
}

// Where one of Pokemon Stadium's grounds is on its way in or out (grStadium_801D4548, `steps` its x14):
// step 4 flattens the old one to a twentieth, step 5 brings the new one up from under it, thin at first,
// as the old one goes down.
Mtx34 StageModel::ground_place(Part& p) const {
  int32_t windmill = 0;
  const Mtx34 root = ground_root(p.ground, p.group, now_, &windmill);
  if (p.group == 9 && p.model->pose().size() > 7) {   // the water's windmill turns half a degree a frame (grStadium_801D1B48)
    p.model->pose()[7].rot[2] -= 0.5f * 3.14159265f / 180.0f * (float)windmill;
  }
  return root;
}

// Where one of Pokemon Stadium's grounds stands at match frame `now`, and how long the water's has been there.
Mtx34 StageModel::ground_root(int ground, int group, int32_t now, int32_t* mill) const {
  uint32_t yaku = 0, w = 0;
  if (archive_.root("yakumono_param", &yaku)) archive_.u32(yaku + 0x14, &w);
  const int steps = w > 1 && w < 3600 ? (int)w : 120;
  float tall = scale_, y = 0;
  if (match_) {
    int32_t rose = INT32_MIN;
    for (const replay::StageEvent& e : match_->grounds) {
      if (e.frame > now) break;
      const int k = now - e.frame;
      const bool coming = e.kind == ground;
      if (e.what == 4 && !coming) { tall = scale_ - (float)k * scale_ * (0.95f / (float)steps); if (tall <= 0.05f * scale_) tall = 0.05f; }
      else if (e.what == 5) {
        const int half = steps / 2;
        if (coming) {
          rose = e.frame;
          tall = scale_ * (0.95f * (float)std::min(k, steps) / (float)steps + 0.05f);
          y = k < half ? -10.0f * scale_ * (1.0f - (float)k / (float)half) : 0.0f;
        } else {
          tall = 0.05f;
          y = k > half ? -10.0f * scale_ * (1.0f - (float)(steps - std::min(k, steps)) / (float)(steps - half)) : 0.0f;
        }
      } else if (e.what == 6) { tall = scale_; y = 0; }
    }
    if (rose != INT32_MIN && mill) *mill = now - rose + 1;
  }
  // The windmill's two groups take the ground's size only.
  const float s[3] = {scale_, tall, scale_}, r[3] = {0, 0, 0}, t[3] = {0, group == 7 || group == 8 ? 0.0f : y, 0};
  return Mtx34::srt(s, r, t);
}

// Each stage's on_check_shadow_render (gr<stage>.c): a fighter's shadow falls on what is under it.
void StageModel::add_shadow_rule(HsdModel& model, int stage, int group) const {
  const HsdModel* m = &model;
  auto y_of = [m](int joint) { return m->joints()[(size_t)joint].world.m[1][3]; };
  const float s = scale_;
  float above = 0.0f;
  switch (stage) {
    case 3: case 4: case 8: above = 1.0f; break;
    case 29: above = 5.0f; break;
    case 10: return;   // Mute City: only its road has a rule, by the two ends of the piece in the picture (not done)
    default: break;
  }
  if (stage == 4)   // Peach's Castle: not on anything from below its right side
    return model.set_shadow_rule([=](const float f[3], int j) { return !(f[0] > 192.0f * s && f[1] < 137.0f * s) && f[1] + above > y_of(j); });
  if (stage == 7)   // Corneria: the Great Fox's nose (joint 8) not from the slope behind it
    return model.set_shadow_rule([=](const float f[3], int j) {
      if (j == 8 && f[0] > -(107.0f * s - ((f[1] - y_of(j)) * (107.0f / 106.0f) + m->joints()[8].world.m[0][3]))) return false;
      return f[1] > y_of(j);
    });
  if (stage == 22 && m->joints().size() > 3) {   // Venom: its lower wing not from above the upper one
    model.reset_pose();
    model.compute();
    const int low = y_of(3) > y_of(2) ? 2 : 3, up = 5 - low;
    return model.set_shadow_rule([=](const float f[3], int j) { return !(j == low && f[1] > y_of(up)) && f[1] > y_of(j); });
  }
  (void)group;
  model.set_shadow_rule([=](const float f[3], int j) { return f[1] + above > y_of(j); });
}

void StageModel::draw(Canvas& canvas, const View3D& view, When when) const {
  if (when != When::BeforeFighters && when != When::All) {
    if (when == When::AfterFighters) draw_layer(canvas, view, 0, View3D::kClear);
    else draw_layer(canvas, view, 3, View3D::kEveryPass);
    return;
  }
  for (const Part& p : parts_)
    if (p.stars && p.shown) {
      canvas.bp(0x22, (uint32_t)view.pixel_width(18) << 8);   // HSD_StateSetPointSize(18): in sixths of a pixel
      p.model->draw(canvas, view);
    }
  draw_layer(canvas, view, 2, View3D::kEveryPass);
  draw_layer(canvas, view, 1, View3D::kEveryPass);
  draw_layer(canvas, view, 0, when == When::All ? View3D::kEveryPass : View3D::kSolid | View3D::kCutOut);
  if (when == When::All) draw_layer(canvas, view, 3, View3D::kEveryPass);
}

// One of the camera's layers: each pass over all of its parts before the next (HSD_GObj_80390ED0).
void StageModel::draw_layer(Canvas& canvas, const View3D& view, int layer, int passes) const {
  View3D fogged = view, clear = view;
  clear.fog = nullptr;
  if (layer == 3) fogged.fog = nullptr;   // the fog is off by then
  for (int pass = 1; pass <= 4; pass <<= 1) {
    if (!(passes & pass)) continue;
    fogged.passes = clear.passes = (uint8_t)pass;
    for (size_t i = 0; i < parts_.size(); ++i) {
      const Part& p = parts_[i];
      if (p.layer != layer || !p.shown || p.mirror_only || p.stars) continue;
      if ((int)i == column_part_) {
        for (int side = 0; side < 2; ++side)
          if (!fod_[side].hidden) { pose_column(side); p.model->draw(canvas, fogged); }
        continue;
      }
      p.model->draw(canvas, p.no_fog ? clear : fogged);
    }
  }
}

// Each side's height at `now` (a match frame), from the replay's heights (the last one set by
// then, else the starting one), whether it is sunk, and its column's animation frame.
void StageModel::fod_platforms_at(int32_t now, float frame) {
  // The columns' places: group 3's joints 4 and 6 in the world (grIzumi_801CBE64), unscaled.
  for (const Part& p : parts_)
    if (p.group == 3) {
      HsdModel& m = *p.model;
      m.reset_pose();
      m.compute();
      for (int side = 0; side < 2; ++side) {
        const size_t j = side ? 6 : 4;
        if (j >= m.joints().size()) continue;
        for (int k = 0; k < 3; ++k) fod_[side].base[k] = m.joints()[j].world.m[k][3] * scale_;
      }
    }
  for (FodSide& side : fod_) {
    side.height = side.start;
    side.hidden = side.start < 0.0f;
    side.at = frame + 1.0f;
    const auto& h = side.heights;
    auto after = [](int32_t f, const std::pair<int32_t, float>& e) { return f < e.first; };
    auto it = std::upper_bound(h.begin(), h.end(), now, after);
    auto was = std::upper_bound(h.begin(), it, now - 1, after);
    side.before = was == h.begin() ? side.start : std::prev(was)->second;
    if (it == h.begin()) continue;
    const size_t last = (size_t)(it - h.begin()) - 1;
    side.height = h[last].second;
    // Sunk: it reached -1 (state 2 into 3) on an earlier frame and has not come back up; the game
    // writes -1 again on the frame it comes back (state 4 into 2), shown from that frame.
    auto& sunk = fod_sunk;
    side.hidden = sunk(side.height) && h[last].first < now;
    // Its column's animation starts again as it comes back (grAnime_801C7FF8 in state 4).
    for (size_t k = last + 1; k-- > 1;)
      if (sunk(h[k].second) && sunk(h[k - 1].second) && h[k].first > h[k - 1].first + 1) { side.at = (float)(now - h[k].first); break; }
  }
}

// The column for one side (grIzumi_801CCBDC and 801CC358): its root at the side's place, unscaled,
// the stage's scale inside it, and its first joint stretched to the height: y by height / its own
// height (at least 0.01), x by half that plus a half.
void StageModel::pose_column(int side) const {
  const Part& p = parts_[(size_t)column_part_];
  HsdModel& m = *p.model;
  const FodSide& s = fod_[side];
  m.reset_pose();
  for (auto& j : m.joints()) j.hidden = (j.flags & (1u << 4)) != 0;
  if (p.anim) apply_anim_joint(archive_, p.anim, s.at, m, true);
  if (p.matanim) m.apply_texture_animation(archive_, p.matanim, s.at);
  put_column(m, side, s.height);
}

// The splashes where a column meets the water and its platform: the same animation's keys, on each side's own column
// while it is up.
void StageModel::column_runs(std::vector<EmitterRun>& out) const {
  if (column_part_ < 0) return;
  const Part& p = parts_[(size_t)column_part_];
  if (!p.anim) return;
  for (int side = 0; side < 2; ++side) {
    const FodSide& s = fod_[side];
    auto add = [&](int32_t from, int32_t until) {
      EmitterRun r;
      r.group = p.group; r.anim = p.anim; r.loop = true; r.from = from; r.until = until; r.id = side + 1;
      r.put = [this, side](HsdModel& m, int32_t now) {
        const auto& h = fod_[side].heights;
        auto it = std::upper_bound(h.begin(), h.end(), now, [](int32_t f, const std::pair<int32_t, float>& e) { return f < e.first; });
        put_column(m, side, it == h.begin() ? fod_[side].start : std::prev(it)->second);
      };
      out.push_back(std::move(r));
    };
    int32_t from = s.start < 0.0f ? INT32_MAX : first_frame_;
    float was = s.start;
    int32_t was_at = INT32_MIN;
    for (const auto& h : s.heights) {
      if (fod_sunk(h.second) && fod_sunk(was) && h.first > was_at + 1) { if (from == INT32_MAX) from = h.first; }   // coming back
      else if (fod_sunk(h.second) && from != INT32_MAX) { add(from, h.first + 1); from = INT32_MAX; }
      was = h.second; was_at = h.first;
    }
    if (from != INT32_MAX) add(from, INT32_MAX);
  }
}

void StageModel::put_column(HsdModel& m, int side, float height) const {
  const FodSide& s = fod_[side];
  auto& pose = m.pose();
  if (pose.empty()) return;
  const float f = std::max(0.01f, height / column_height_);
  for (int k = 0; k < 3; ++k) pose[0].pos[k] = s.base[k];
  pose[0].scale[0] = scale_ * (0.5f * f + 0.5f);
  pose[0].scale[1] = scale_ * f;
  pose[0].scale[2] = scale_;
  m.compute();
}

void StageModel::draw_reflection(Canvas& canvas, const View3D& main, const float eye[3], const float interest[3], int rx, int ry,
                                 const std::function<void(const View3D&)>& draw_others) {
  if (!has_reflection()) return;
  // grIzumi_801CCEA0: the main camera's near, far, field of view and aspect; its eye and interest
  // with y negated.
  const float e[3] = {eye[0], -eye[1], eye[2]}, at[3] = {interest[0], -interest[1], interest[2]};
  View3D v = main;
  v.x = (float)rx; v.y = (float)ry; v.w = (float)kReflectionW; v.h = (float)kReflectionH;
  v.view = View3D::look_at(e, at);
  v.shadows = nullptr;
  canvas.rect((float)rx, (float)ry, (float)(rx + kReflectionW), (float)(ry + kReflectionH), Color(255, 255, 255));
  const Part& mirror = parts_[(size_t)reflection_part_];
  if (mirror.shown) mirror.model->draw(canvas, v);
  draw_others(v);
  canvas.copy_picture(rx, ry, kReflectionW, kReflectionH, reflection_image_, true);
  // MTXLightPerspective(fov, aspect, 0.49, -0.49, 0.5, 0.5) times the mirror's view.
  const float cot = 1.0f / std::tan(v.fov_y * 0.5f * 3.14159265f / 180.0f);
  Mtx34 lp;
  for (auto& row : lp.m) for (float& x : row) x = 0.0f;
  lp.m[0][0] = cot / v.aspect * 0.49f; lp.m[0][2] = -0.5f;
  lp.m[1][1] = cot * -0.49f;          lp.m[1][2] = -0.5f;
  lp.m[2][2] = -1.0f;
  const Mtx34 m = lp * v.view;
  for (Part& p : parts_) if (!p.mirror_only) p.model->set_texture_projection(m);
}

bool StageModel::point(int id, float out[3]) const {
  auto it = points_.find(id);
  if (it == points_.end()) return false;
  for (int k = 0; k < 3; ++k) out[k] = it->second[(size_t)k];
  return true;
}

bool StageModel::joint_place(int group, int joint, float out[3]) const {
  for (const Part& p : parts_) {
    if (p.group != group || joint < 0 || (size_t)joint >= p.model->joints().size()) continue;
    for (int k = 0; k < 3; ++k) out[k] = p.model->joints()[(size_t)joint].world.m[k][3];
    return true;
  }
  return false;
}

bool StageModel::quake(int kind, float frame, float out[2], bool loop) const {
  out[0] = out[1] = 0;
  uint32_t desc = 0, anims = 0, aj = 0, aobj = 0, fobj = 0;
  if (kind < 0 || kind > 3 || frame < 0 || !archive_.root("quake_model_set", &desc) || !archive_.pointer(desc + 4, &anims) ||
      !archive_.pointer(anims + 4u * (uint32_t)kind, &aj) || !archive_.pointer(aj + 8, &aobj))
    return false;
  auto f32at = [&](uint32_t at) { uint32_t w = 0; archive_.u32(at, &w); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; };
  const float end = f32at(aobj + 4);
  if (loop && end > 0) frame = std::fmod(frame, end);
  if (frame > end) return false;   // grLib_801C9C40: the shake's object goes when its animation ends
  for (bool more = archive_.pointer(aobj + 8, &fobj); more; more = archive_.pointer(fobj, &fobj)) {
    uint32_t length = 0, data = 0;
    archive_.u32(fobj + 4, &length);
    const uint8_t* h = archive_.bytes(fobj + 0x0C, 3);
    if (!h || (h[0] != 5 && h[0] != 6) || !archive_.pointer(fobj + 0x10, &data)) continue;
    const uint8_t* b = archive_.bytes(data, length);
    if (b) out[h[0] - 5] = evaluate_track(b, length, (int16_t)f32at(fobj + 8), h[1], h[2], frame);
  }
  return true;
}

}  // namespace launcher
