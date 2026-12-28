// The match HUD for the replay preview (see match_hud.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "match_hud.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <functional>

#include "effects.h"
#include "hsd_anim.h"

namespace launcher {

namespace {

constexpr uint32_t kJObjHidden = 1u << 4;
enum { kHundreds, kTens, kOnes, kPercent };   // IfDamagePlace: DmgNum's children in order

float f32_at(const Archive& a, uint32_t at) {
  uint32_t w = 0;
  a.u32(at, &w);
  float v;
  std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : 0.0f;
}

// A DynamicModelDesc (joint, anims, matanims, shapeanims) named `root` (an array of them): the k-th.
bool model_desc(const Archive& a, const char* root, uint32_t* desc, int k = 0) {
  uint32_t at = 0;
  return a.root(root, &at) && a.pointer(at + 4 * (uint32_t)k, desc);
}
// The i-th entry of the desc's anims (+4) or matanims (+8) array.
uint32_t desc_entry(const Archive& a, uint32_t desc, uint32_t field, int i) {
  uint32_t arr = 0, out = 0;
  if (!a.pointer(desc + field, &arr) || !a.pointer(arr + 4 * (uint32_t)i, &out)) return 0;
  return out;
}
// Every node of an animation tree (AnimJoint or MatAnimJoint: child +0, next +4), depth first:
// the k-th goes with the model's k-th joint.
std::vector<uint32_t> tree_nodes(const Archive& a, uint32_t root) {
  std::vector<uint32_t> out;
  std::function<void(uint32_t, int)> walk = [&](uint32_t n, int depth) {
    for (int guard = 0; guard < 256 && out.size() < 512 && depth < 32; ++guard) {
      out.push_back(n);
      uint32_t c = 0, next = 0;
      if (a.pointer(n, &c)) walk(c, depth + 1);
      if (!a.pointer(n + 4, &next)) break;
      n = next;
    }
  };
  if (root) walk(root, 0);
  return out;
}
// A MatAnimJoint node's first MatAnim's TexAnim (matanim +8, texanim +8).
uint32_t node_texanim(const Archive& a, uint32_t node) {
  uint32_t ma = 0, ta = 0;
  if (!node || !a.pointer(node + 8, &ma) || !a.pointer(ma + 8, &ta)) return 0;
  return ta;
}

// HSD_Randf's part, made repeatable: the same frame always shakes the same way (the preview seeks).
float rand01(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  return (float)(h >> 8) / 16777216.0f;
}

// gm_80168B34: a character's place in the stock icons' (and emblems') texture animations, for the
// external id `ckind`, the fighter it is now (internal, Zelda's Sheik turns the icon) and costume.
int icon_index(int ckind, int now_kind, int costume) {
  if (ckind == 0x1D) return 58;                    // Giga Bowser
  if (ckind == 0x1B || ckind == 0x1C) return 26;   // the wireframes
  if (ckind == 0x1A) return 28;                    // Master Hand
  if (ckind == 0x1E) return 27;                    // Crazy Hand
  if (ckind == 0x1F) return 59;                    // Sandbag
  int base = ckind;
  if (ckind == 0x12 || ckind == 0x13) base = now_kind == 7 ? 0x19 : 0x12;   // Zelda, Sheik
  else if (ckind == 0x20) base = 0x0E;             // Popo
  else if (ckind > 0x13) base = ckind - 1;
  if (ckind < 26 && ckind != 3 && !FighterModel::costume_code(ckind, costume)) costume = 0;   // an added costume: neutral, as who doesn't have it sees it
  return base + costume * 30;
}

Mtx34 translate(const float p[3]) {
  Mtx34 m;
  m.m[0][3] = p[0]; m.m[1][3] = p[1]; m.m[2][3] = p[2];
  return m;
}

void hide_subtree(HsdModel& m, size_t j, bool hidden) {
  auto& js = m.joints();
  if (j >= js.size()) return;
  js[j].hidden = hidden;
  for (size_t k = j + 1; k < js.size(); ++k) {
    int p = js[k].parent;
    while (p >= 0 && (size_t)p != j) p = js[(size_t)p].parent;
    if (p < 0) break;
    js[k].hidden = hidden;
  }
}

// The longest of an AnimJoint tree's AObj end frames.
float anim_joint_end(const Archive& a, uint32_t aj) {
  float end = 0.0f;
  std::function<void(uint32_t, int)> walk = [&](uint32_t j, int depth) {
    for (int guard = 0; guard < 256 && j && depth < 64; ++guard) {
      uint32_t aobj = 0, w = 0, child = 0, next = 0;
      if (a.pointer(j + 8, &aobj) && a.u32(aobj + 4, &w)) { float f; std::memcpy(&f, &w, 4); if (std::isfinite(f)) end = std::max(end, f); }
      if (a.pointer(j, &child)) walk(child, depth + 1);
      if (!a.pointer(j + 4, &next)) break;
      j = next;
    }
  };
  walk(aj, 0);
  return end;
}

void reset_hidden(HsdModel& m) {
  for (auto& j : m.joints()) j.hidden = (j.flags & kJObjHidden) != 0;
}

}  // namespace

bool MatchHud::load(Canvas& c, const FighterFiles& files, const replay::Summary& r, const replay::Frames* frames, bool playing) {
  loaded_ = false;
  players_.clear();
  for (Sign& sg : signs_) sg = Sign();
  timer_.reset();
  frames_ = frames;
  for (Tag& t : tags_) t = Tag();
  bursts_.clear();
  followed_ = INT32_MIN;
  if (!frames || !frames->ok || !files.disc_file) return false;
  std::vector<uint8_t> bytes;
  if (!files.disc_file("IfAll.usd", bytes) && !files.disc_file("IfAll.dat", bytes)) return false;
  if (!archive_.load(std::move(bytes))) return false;
  const Archive& a = archive_;

  // ifAll_802F390C: the scene's camera and light, and the layout's places (its model's joints).
  uint32_t scene = 0, models = 0, model = 0, joint = 0;
  if (!a.root("ScInfDmg_scene_data", &scene)) return false;
  {
    uint32_t cams = 0, desc = 0, p = 0;
    if (a.pointer(scene + 4, &cams) && a.pointer(cams, &desc)) {
      if (a.pointer(desc + 0x18, &p)) for (int k = 0; k < 3; ++k) eye_[k] = f32_at(a, p + 4 + 4 * (uint32_t)k);
      if (a.pointer(desc + 0x1C, &p)) for (int k = 0; k < 3; ++k) interest_[k] = f32_at(a, p + 4 + 4 * (uint32_t)k);
      near_ = f32_at(a, desc + 0x28); far_ = f32_at(a, desc + 0x2C);
      fov_ = f32_at(a, desc + 0x30); aspect_ = f32_at(a, desc + 0x34);
      if (!(fov_ > 1 && fov_ < 170)) fov_ = 41.539f;
      if (!(aspect_ > 0.1f && aspect_ < 10)) aspect_ = 1.216667f;
      if (!(near_ > 0 && far_ > near_)) { near_ = 1; far_ = 3500; }
    }
  }
  load_scene_lights(a, "ScInfDmg_scene_data", lights_);
  std::vector<std::array<float, 3>> places;   // each layout joint's world position, depth first
  if (a.pointer(scene, &models) && a.pointer(models, &model) && a.pointer(model, &joint)) {
    std::function<void(uint32_t, const Mtx34&, int)> walk = [&](uint32_t j, const Mtx34& parent, int depth) {
      for (int guard = 0; guard < 64 && places.size() < 64 && depth < 16; ++guard) {
        float rot[3], scale[3], pos[3];
        for (int k = 0; k < 3; ++k) {
          rot[k] = f32_at(a, j + 0x14 + 4 * (uint32_t)k);
          scale[k] = f32_at(a, j + 0x20 + 4 * (uint32_t)k);
          pos[k] = f32_at(a, j + 0x2C + 4 * (uint32_t)k);
        }
        const Mtx34 w = parent * Mtx34::srt(scale, rot, pos);
        places.push_back({w.m[0][3], w.m[1][3], w.m[2][3]});
        uint32_t ch = 0, next = 0;
        if (a.pointer(j + 8, &ch)) walk(ch, w, depth + 1);
        if (!a.pointer(j + 0x0C, &next)) break;
        j = next;
      }
    };
    walk(joint, Mtx34(), 0);
  }
  auto place = [&](size_t k, float out[3]) {
    if (k < places.size()) for (int i = 0; i < 3; ++i) out[i] = places[k][(size_t)i];
  };
  place(0x0D, timer_pos_);

  // The rules (the game info's bit fields, StartMeleeRules): how many places the HUD has (x0_3),
  // the match's kind (x0_0), the timer (x0_6 on, x0_7 counting up), the damage shown (x2_6).
  int count = (frames->rules[0] >> 2) & 7;
  if (count < 1 || count > 4) count = 4;   // five and six are not versus games
  match_kind_ = frames->rules[0] >> 5;
  show_damage_ = (frames->rules[2] & 0x02) != 0;
  timer_up_ = (frames->rules[0] & 1) != 0;
  time_limit_ = frames->timer;
  const bool timer_on = (frames->rules[0] & 2) != 0 && (timer_up_ || time_limit_ > 0);

  // The models (DmgNum, DmgMrk, Stc_scemdls, ScInfTim): one copy of the archive in guest memory.
  uint32_t num = 0, mark = 0, stock = 0, tim = 0;
  if (!model_desc(a, "DmgNum_scene_models", &num) || !model_desc(a, "DmgMrk_scene_models", &mark) ||
      !model_desc(a, "Stc_scemdls", &stock))
    return false;
  uint32_t num_joint = 0, mark_joint = 0, stock_joint = 0, tim_joint = 0;
  a.pointer(num, &num_joint); a.pointer(mark, &mark_joint); a.pointer(stock, &stock_joint);
  num_anims_[0] = desc_entry(a, num, 4, 0);
  num_anims_[1] = desc_entry(a, num, 4, 1);
  {
    // (*damage_num_matanims)[0]->child->matanim->texanim, and ->child->next->next->next's.
    const std::vector<uint32_t> n = tree_nodes(a, desc_entry(a, num, 8, 0));
    digit_texanim_ = n.size() > 1 ? node_texanim(a, n[1]) : 0;
    percent_texanim_ = n.size() > 4 ? node_texanim(a, n[4]) : 0;
    const std::vector<uint32_t> m = tree_nodes(a, desc_entry(a, mark, 8, 0));
    mark_texanim_ = m.size() > 1 ? node_texanim(a, m[1]) : 0;
    stock_anim_nodes_ = tree_nodes(a, desc_entry(a, stock, 4, 0));
    for (uint32_t node : tree_nodes(a, desc_entry(a, stock, 8, 0))) stock_texanims_.push_back(node_texanim(a, node));
  }
  uint32_t base = 0;
  auto make = [&](uint32_t j) -> std::unique_ptr<HsdModel> {
    auto m = std::make_unique<HsdModel>();
    if (!j || !m->load_at(c, a, j, base)) return nullptr;
    if (!base) base = m->base();
    m->set_overlay(true);
    return m;
  };
  // The start signs: READY, then GO as it ends (gm_Scene_Vs_OnEnter, fn_8016B7F8). Unless the
  // rules start the match without them (StartMeleeRules x1_2: entry 8, which has no model).
  if (!(frames->rules[1] & 0x20)) {
    int32_t at = frames->first;
    for (int k = 0; k < 2; ++k) {
      uint32_t desc = 0, joint = 0;
      Sign& sg = signs_[k];
      if (!model_desc(a, "ScInfCnt_scene_models", &desc, 3 + k) || !a.pointer(desc, &joint)) break;
      sg.model = make(joint);
      sg.anim = desc_entry(a, desc, 4, 0);
      sg.matanim = desc_entry(a, desc, 8, 0);
      sg.end = sg.model && sg.anim ? anim_joint_end(a, sg.anim) : 0.0f;
      sg.start = at;   // frame 1 of its animation (made the frame before, stepped once a frame)
      at += (int32_t)std::ceil(sg.end) - 1;   // the next comes the frame this one ends
    }
  }
  if (end_at_ != INT32_MAX) {
    uint32_t desc = 0, joint = 0;
    Sign& sg = signs_[2];
    if (model_desc(a, "ScInfCnt_scene_models", &desc, (uint32_t)end_sign_) && a.pointer(desc, &joint)) {
      sg.model = make(joint);
      sg.anim = desc_entry(a, desc, 4, 0);
      sg.matanim = desc_entry(a, desc, 8, 0);
      sg.end = sg.model && sg.anim ? anim_joint_end(a, sg.anim) : 0.0f;
      sg.start = end_at_;
      sg.stays = true;
    }
  }
  // The magnifying glass (ifMagnify_802FC870: IfAll's "lupe" -> its models -> the first; a 64x64
  // image per player that its camera's picture is copied into).
  lupe_.reset();
  {
    uint32_t lupe = 0, list = 0, joint = 0;
    if (a.root("lupe", &lupe) && a.pointer(lupe, &list) && a.pointer(list, &joint)) lupe_ = make(joint);
    std::vector<uint8_t> black(64 * 64 * 2, 0);
    for (Magnify& mg : mag_) {
      mg = Magnify();
      if (!lupe_) continue;
      const uint32_t at = c.upload_raw(black.data(), black.size());
      if (at) { mg.image.addr = at; mg.image.width = 64; mg.image.height = 64; mg.image.format = 4; }
    }
  }
  uint32_t pnm = 0, pnm_joint = 0;
  if (model_desc(a, "ScInfPnm_scene_models", &pnm)) a.pointer(pnm, &pnm_joint);
  if (timer_on && model_desc(a, "ScInfTim_scene_models", &tim) && a.pointer(tim, &tim_joint)) {
    timer_ = make(tim_joint);
    for (uint32_t node : tree_nodes(a, desc_entry(a, tim, 8, 0))) timer_texanims_.push_back(node_texanim(a, node));
  }

  // ifAll_802F343C: the places for `count` players, by port.
  static const int kPlaces[5][4] = {{2, 3, 4, 5}, {9, -1, -1, -1}, {11, 12, -1, -1}, {8, 9, 10, -1}, {2, 3, 4, 5}};
  for (int port = 0; port < 4; ++port) {
    const replay::PlayerSummary& pl = r.players[port];
    if (!pl.present || port >= count || kPlaces[count][port] < 0) continue;
    Player p;
    p.port = port;
    p.character = pl.character;
    p.costume = pl.color;
    place((size_t)kPlaces[count][port], p.pos);
    const bool human = pl.type == 0;
    std::memcpy(p.emblem_rgb, player_color(pl, port, frames->teams), 3);
    std::memcpy(p.port_rgb, p.emblem_rgb, 3);
    // Its tag (un_802FC9B4: un_803F98B8's frame for the port and team; CP in the team's colour or grey).
    if (pnm_joint) {
      static const uint8_t kFrame[5][5] = {{0, 1, 3, 0, 16}, {4, 5, 7, 5, 17}, {8, 9, 11, 10, 18}, {12, 13, 15, 15, 19}, {16, 17, 19, 18, 18}};
      const float f = kFrame[human ? port : 4][frames->teams ? std::clamp(pl.team, 0, 4) : human ? 3 : 4];
      if ((tags_[port].model = make(pnm_joint))) {
        if (const uint32_t aj = desc_entry(a, pnm, 4, 0)) apply_anim_joint(a, aj, f, *tags_[port].model, false);
        if (const uint32_t ma = desc_entry(a, pnm, 8, 0)) tags_[port].model->apply_texture_animation(a, tags_[port].matanim = ma, tags_[port].frame = f);
      }
    }
    p.digits = make(num_joint);
    p.emblem = make(mark_joint);
    p.stocks = make(stock_joint);
    if (!p.digits || !p.emblem || !p.stocks) continue;

    p.spawns.push_back(frames->first - 1);   // made as the match's scene starts
    for (int32_t& l : p.lost) l = INT32_MAX;
    p.start_stocks = pl.start_stocks;
    players_.push_back(std::move(p));
  }
  loaded_ = !players_.empty() || timer_;
  if (!playing) follow(frames->last);
  return loaded_;
}

// The match through each port's eyes: when its display was made and flew apart, when the shown damage went up or down,
// when each stock went (and its icon burst), when its tag is up.
void MatchHud::follow(int32_t last) {
  if (!loaded_ || !frames_) return;
  last = std::min(last, frames_->last);
  for (int32_t f = std::max(frames_->first, followed_ == INT32_MIN ? frames_->first : followed_ + 1); f <= last; ++f) {
    followed_ = f;
    for (Player& p : players_) {
      p.tag_up.push_back(p.tag.step(*frames_, p.port, f, tag_settings_));
      const replay::FighterFrame* ff = frames_->at(p.port, 0, f);
      if (!ff) continue;
      if (p.start_stocks <= 0) p.start_stocks = ff->stocks;
      const int had = p.final_frame == INT32_MIN ? ff->stocks : p.final_stocks;
      p.final_frame = f;
      p.final_stocks = ff->stocks;
      for (int k = 0; k < 5; ++k) if (p.lost[k] == INT32_MAX && ff->stocks <= k) p.lost[k] = f;
      if (match_kind_ == 1)
        for (int k = ff->stocks; k < std::min(had, 5); ++k) burst(p, k, f);
      // The Dead states. The damage flies apart when the KO is counted (ftCo_800D34E0 ->
      // ifStatus_TriggerStockLoss): as a blast KO begins, at the end of a star KO's flight, at the
      // end of a fall onto the screen.
      const bool dead = ff->action <= 0x0A;
      if (dead && !p.prev_dead) {
        const int32_t ko = ko_frame(*frames_, p.port, 0, f);
        p.deaths.push_back(ko == INT32_MIN ? f : ko);
        p.waiting = true;
      }
      p.prev_dead = dead;
      if (p.waiting) {
        if (ff->action != 0x0C) continue;   // made again as it comes back (Rebirth: fn_8016719C)
        p.waiting = false;
        p.spawns.push_back(f);
        p.prev = -1;
      }
      const int d = damage_at(p, f);
      if (p.prev >= 0 && d > p.prev) { p.ups.push_back(f); p.up_by.push_back(d - p.prev); }
      if (p.prev >= 0 && d < p.prev) p.downs.push_back(f);
      p.prev = d;
    }
  }
}

// Stock icon `k` goes off where it stands (efSync 0x474 at the row's place and the icon's own).
void MatchHud::burst(Player& p, int k, int32_t frame) {
  HsdModel& m = *p.stocks;
  const size_t j = (size_t)(1 + k);
  m.reset_pose();
  if (j < stock_anim_nodes_.size() && stock_anim_nodes_[j]) apply_anim_joint(archive_, stock_anim_nodes_[j], 0.0f, m, false, j, false);
  if (j >= m.pose().size()) return;
  StockBurst b{frame, {}};
  for (int i = 0; i < 3; ++i) b.pos[i] = p.pos[i] + m.pose()[j].pos[i];
  bursts_.push_back(b);
}

bool MatchHud::tag_up(int port, int32_t frame) const {
  if (!frames_ || frame < frames_->first) return false;
  frame = std::min(frame, end_at_);   // (the fighters stand still under "Game!", and their tags with them)
  const size_t i = (size_t)(frame - frames_->first);
  for (const Player& p : players_) if (p.port == port) return i < p.tag_up.size() && p.tag_up[i];
  return false;
}

void MatchHud::set_tag(int port, bool on, float sx, float sy) {
  if (port < 0 || port >= 4) return;
  tags_[port].on = on && tags_[port].model;
  tags_[port].x = sx;
  tags_[port].y = sy;
}

// fn_802FCAC4: a flat camera of the screen's 640x480 (nametag_CObjDesc), the tag ten times its size.
void MatchHud::draw_tags(Canvas& c, float x, float y, float w, float h) {
  View3D v;
  v.x = x; v.y = y; v.w = w; v.h = h;
  const float eye[3] = {0, 0, 300}, at[3] = {0, 0, 0};
  v.view = View3D::look_at(eye, at);
  v.ortho = true;
  v.left = 0; v.right = 640; v.top = 0; v.bottom = -480;
  v.near_z = 0.1f; v.far_z = 32768.0f;
  for (Tag& t : tags_) {
    if (!t.on || !t.model) continue;
    auto& root = t.model->pose()[0];
    root.pos[0] = t.x; root.pos[1] = -t.y; root.pos[2] = 0;
    for (int k = 0; k < 3; ++k) root.scale[k] = 10.0f;
    t.model->compute();
    t.model->draw(c, v);
  }
}

int MatchHud::damage_at(const Player& p, int32_t frame) const {
  const replay::FighterFrame* f = frames_ ? frames_->at(p.port, 0, frame) : nullptr;
  if (!f || !std::isfinite(f->percent)) return 0;
  // Player_SetHPByIndex keeps it as a whole number (the float's integer part), 999 at most.
  return std::clamp((int)f->percent, 0, 999);
}

MatchHud::DigitState MatchHud::digits_at(Player& p, int32_t spawn, int32_t frame) {
  DigitState s{};
  HsdModel& m = *p.digits;
  // The animation it shows: DmgNum's first as it is made, its second after the damage goes down
  // (ifStatus_802F4EDC: flags.unk10), each held at its end.
  int set = 0;
  float t = (float)(frame - spawn);
  auto down = std::upper_bound(p.downs.begin(), p.downs.end(), frame);
  if (down != p.downs.begin() && *(down - 1) > spawn) { set = 1; t = (float)(frame - *(down - 1)); }
  m.reset_pose();
  if (num_anims_[set]) apply_anim_joint(archive_, num_anims_[set], std::max(0.0f, t), m, false);
  // The digits and their colour are set before the damage is read again, so they change the frame after it does; the
  // shaking below starts at once (ifStatus_802F4EDC, then the count's proc).
  const int dmg = damage_at(p, std::max(spawn, frame - 1));
  s.damage = dmg;
  float bx[4], by[4];
  for (int i = 0; i < 4; ++i) {
    const size_t j = (size_t)(1 + i);
    bx[i] = j < m.pose().size() ? m.pose()[j].pos[0] : 0.0f;
    by[i] = j < m.pose().size() ? m.pose()[j].pos[1] : 0.0f;
    s.x[i] = bx[i]; s.y[i] = by[i];
  }
  // A "1" is narrower: the digits close up around it.
  const float ones = dmg % 10 == 1 ? 0.5069f : 0.0f;
  const float tens = (dmg % 100) / 10 == 1 ? 0.5069f : 0.0f;
  const float hundreds = (dmg % 1000) / 100 == 1 ? 0.5069f : 0.0f;
  s.x[kPercent] = bx[kPercent] - ones;
  s.x[kTens] = bx[kTens] + ones + tens;
  s.x[kHundreds] = bx[kHundreds] + ones + tens + tens + hundreds;
  // Hit: ten frames of shaking (ifStatus_802F4B84), harder for a bigger hit; the last puts them back.
  auto up = std::upper_bound(p.ups.begin(), p.ups.end(), frame);
  if (up != p.ups.begin() && *(up - 1) > spawn && frame - *(up - 1) <= 8) {
    const int32_t at = *(up - 1);
    const int by_much = p.up_by[(size_t)(up - 1 - p.ups.begin())];
    const float mag = std::clamp(0.1014f * (float)by_much, 0.1014f, 1.5207f);
    for (int i = 0; i < 4; ++i) {
      float ox = mag * 2.0f * (rand01((uint32_t)frame, (uint32_t)(p.port * 8 + i), 1) - 0.5f);
      float oy = mag * 2.0f * (rand01((uint32_t)frame, (uint32_t)(p.port * 8 + i), 2) - 0.5f);
      ox += ox < 0 ? -0.2028f : 0.2028f;
      oy += oy < 0 ? -0.2028f : 0.2028f;
      s.x[i] = bx[i] + ox;
      s.y[i] = by[i] + oy;
    }
    (void)at;
  }
  return s;
}

// gm_80160968's colours (lbl_803B7864) and gm_80160854's choice of them.
const uint8_t* MatchHud::player_color(const replay::PlayerSummary& pl, int port, bool teams) {
  static const uint8_t kColors[9][3] = {{0x99, 0x1A, 0x1A}, {0x33, 0x33, 0x80}, {0x80, 0x66, 0x00}, {0x1A, 0x66, 0x1A}, {0x66, 0x66, 0x66},
                                        {0x66, 0x4D, 0x4D}, {0x4D, 0x4D, 0x66}, {0x66, 0x59, 0x33}, {0x4D, 0x66, 0x4D}};
  static const int kTeam[5][2] = {{0, 5}, {1, 6}, {3, 8}, {2, 7}, {4, 4}};
  const bool human = pl.type == 0;
  return kColors[teams ? kTeam[std::clamp(pl.team, 0, 4)][human ? 0 : 1] : human ? port & 3 : 4];
}

void MatchHud::set_player_color(int port, int rgb) {
  for (Player& p : players_) {
    if (p.port != port) continue;
    if (rgb < 0) std::memcpy(p.emblem_rgb, p.port_rgb, 3);
    else { p.emblem_rgb[0] = (uint8_t)(rgb >> 16); p.emblem_rgb[1] = (uint8_t)(rgb >> 8); p.emblem_rgb[2] = (uint8_t)rgb; }
    // Its tag as ifnametag.c's NameTag_RenderCallback has it: the letters and the mark under them in the colour, their
    // plate a fifth of it.
    Tag& t = tags_[port];
    if (!t.model) continue;
    if (rgb < 0) { if (t.matanim) t.model->apply_texture_animation(archive_, t.matanim, t.frame); continue; }
    uint8_t plate[3];
    for (int k = 0; k < 3; ++k) plate[k] = (uint8_t)(p.emblem_rgb[k] * 51 / 255);
    t.model->set_mesh_diffuse(1, 0, p.emblem_rgb);
    t.model->set_mesh_diffuse(1, 1, p.emblem_rgb);
    t.model->set_mesh_diffuse(1, 2, plate);
  }
}

void MatchHud::draw_damage(Canvas& c, const View3D& v, Player& p, int32_t frame) {
  // The emblem (ifStatus_802F61FC): the series' symbol (a texture animation's frame for the
  // character), in the port's colour, a quarter unit right of the place, behind the digits.
  {
    HsdModel& m = *p.emblem;
    int ck = p.character;
    if (ck == 0x1A || ck == 0x1D || ck == 0x1E) ck = 0x1B;   // Master Hand, Giga Bowser, Crazy Hand: the boy's
    if (mark_texanim_) m.apply_tex_anim(archive_, mark_texanim_, 1, 0.5f + (float)icon_index(ck, 0, 0));
    m.set_material_mode(1, 0, 0, p.emblem_rgb);
    const float at[3] = {p.pos[0] + 0.25f, p.pos[1], p.pos[2]};
    m.compute(translate(at));
    m.draw(c, v);
  }
  if (!show_damage_) return;
  auto sp = std::upper_bound(p.spawns.begin(), p.spawns.end(), frame);
  if (sp == p.spawns.begin()) return;
  const int32_t spawn = *(sp - 1);
  auto dt = std::upper_bound(p.deaths.begin(), p.deaths.end(), frame);
  const int32_t death = dt != p.deaths.begin() ? *(dt - 1) : INT32_MIN;
  DigitState s;
  if (death > spawn) {
    // KO'd (ifStatus_PercentOnDeathAnimationThink): the digits as they were fly apart, each its
    // own way, up and then falling, and stay where they leave the picture.
    s = digits_at(p, spawn, std::max(spawn, death - 1));
    float vx[4], vy[4];
    bool flip = false;
    for (int i = 0; i < 4; ++i) {
      const float a = 0.6083f * rand01((uint32_t)death, (uint32_t)(p.port * 8 + i), 3), b = 0.3041f;
      vx[i] = flip ? -a - b : a + b;
      flip = !flip;
      vy[i] = 0.811f * rand01((uint32_t)death, (uint32_t)(p.port * 8 + i), 4) + 1.2165f;
    }
    for (int32_t f = death + 1; f <= frame; ++f) {
      bool moving = false;
      for (int i = 0; i < 4; ++i) {
        if (std::fabs(s.x[i]) < 100.0f) { s.x[i] += vx[i]; moving = true; }
        if (s.y[i] > -100.0f) { s.y[i] += vy[i]; vy[i] -= 0.2028f; moving = true; }
      }
      if (!moving) break;
    }
  } else {
    s = digits_at(p, spawn, frame);
  }
  HsdModel& m = *p.digits;
  const int dmg = s.damage;
  const int digit[3] = {(dmg % 1000) / 100, (dmg % 100) / 10, dmg % 10};
  reset_hidden(m);
  auto& js = m.joints();
  for (int i = 0; i < 4; ++i) {
    const size_t j = (size_t)(1 + i);
    if (j >= m.pose().size()) continue;
    m.pose()[j].pos[0] = s.x[i];
    m.pose()[j].pos[1] = s.y[i];
    if (i < 3 && digit_texanim_) m.apply_tex_anim(archive_, digit_texanim_, (int)j, 2.0f * (float)digit[i]);
  }
  if (percent_texanim_) m.apply_tex_anim(archive_, percent_texanim_, 1 + kPercent, 0.0f);
  if (js.size() > 2) {
    hide_subtree(m, 1 + kHundreds, digit[0] == 0);
    hide_subtree(m, 1 + kTens, digit[0] == 0 && digit[1] == 0);
  }
  // White to dark red by 300%.
  const float k = (float)std::clamp(dmg, 0, 300) / 300.0f;
  const uint8_t rgb[3] = {(uint8_t)(int)(k * (0x50 - 0xFF) + 0xFF), (uint8_t)(int)(k * (0x00 - 0xFF) + 0xFF), (uint8_t)(int)(k * (0x00 - 0xFF) + 0xFF)};
  for (int i = 0; i < 4; ++i) m.set_material_mode(1 + i, 0, 0, rgb);
  m.pose()[0].pos[0] = p.pos[0]; m.pose()[0].pos[1] = p.pos[1]; m.pose()[0].pos[2] = p.pos[2];
  m.compute();
  m.draw(c, v);
}

void MatchHud::draw_stocks(Canvas& c, const View3D& v, Player& p, int32_t frame) {
  HsdModel& m = *p.stocks;
  const replay::FighterFrame* ff = frames_->at(p.port, 0, frame);
  int stocks = ff ? ff->stocks : frame > p.final_frame ? p.final_stocks : p.start_stocks;
  if (stocks > 99) stocks = 99;
  if (stocks < 0) stocks = 1;
  const int now_kind = ff ? ff->character : -1;
  const float icon = (float)icon_index(p.character, now_kind, p.costume);
  m.reset_pose();
  reset_hidden(m);
  hide_subtree(m, 6, true);   // the stolen stocks' icons (team games)
  hide_subtree(m, 7, true);
  hide_subtree(m, 8, true);   // the coin count
  int anim[5] = {0, 10, 10, 10, 10};
  bool shown[5] = {true, false, false, false, false};
  if (match_kind_ == 1 && stocks <= 5) {
    // ifStock_802F8298: an icon a stock; one lost plays its animation out over ten frames.
    hide_subtree(m, 14, true);
    for (int i = 0; i < 5; ++i) {
      shown[i] = i < std::max(p.start_stocks, stocks);
      anim[i] = i < stocks ? 0 : (int)std::clamp<int64_t>((int64_t)frame - p.lost[i] + 1, 1, 10);
    }
  } else if (match_kind_ == 1) {
    // More than five: one icon and the count ("x 12").
    for (int i = 0; i < 5; ++i) shown[i] = true;
    const int tens = stocks >= 10 ? stocks / 10 : stocks;
    if (stock_texanims_.size() > 16 && stock_texanims_[16]) m.apply_tex_anim(archive_, stock_texanims_[16], 16, (float)tens);
    if (stocks >= 10) {
      if (stock_texanims_.size() > 15 && stock_texanims_[15]) m.apply_tex_anim(archive_, stock_texanims_[15], 15, (float)(stocks % 10));
    } else {
      hide_subtree(m, 15, true);
    }
  } else {
    hide_subtree(m, 14, true);   // a timed match: the one icon
  }
  for (int i = 0; i < 5; ++i) {
    const size_t j = (size_t)(1 + i);
    if (!shown[i]) { hide_subtree(m, j, true); continue; }
    if (j < stock_anim_nodes_.size() && stock_anim_nodes_[j])
      apply_anim_joint(archive_, stock_anim_nodes_[j], (float)anim[i], m, false, j, false);
    if (j < stock_texanims_.size() && stock_texanims_[j]) m.apply_tex_anim(archive_, stock_texanims_[j], (int)j, icon);
  }
  m.pose()[0].pos[0] = p.pos[0]; m.pose()[0].pos[1] = p.pos[1]; m.pose()[0].pos[2] = p.pos[2];
  m.compute();
  m.draw(c, v);
}

void MatchHud::draw_timer(Canvas& c, const View3D& v, int32_t frame) {
  if (!timer_) return;
  HsdModel& m = *timer_;
  // gmVs's tick (from "GO"): a second every sixty frames; the hundredths from the frames into it. (Read off the game's
  // own digits on every frame of three seconds: frame F shows F ticks.)
  const int64_t ticks = std::max<int64_t>(0, frame);
  int seconds, centi;
  if (timer_up_) {
    seconds = (int)(ticks / 60);
    centi = (int)(99.0f * (float)(ticks % 60) / 59.0f);
  } else {
    const int64_t n = 59 + ticks;   // starts a frame before the next second
    seconds = (int)std::max<int64_t>(0, time_limit_ - n / 60);
    centi = 99 - (int)(99.0f * (float)(n % 60) / 59.0f);
    if (seconds == 0 && time_limit_ - n / 60 < 0) centi = 0;
  }
  // ifTime_SetTime: digits[k] is the model's joint k + 1.
  const int value[10] = {0, 0, 0, 0, ((seconds / 60) % 100) / 10, (seconds / 60) % 60 % 10, (centi % 100) / 10, centi % 10, ((seconds % 60) % 100) / 10, (seconds % 60) % 10};
  reset_hidden(m);
  for (int k = 0; k < 10; ++k) {
    const size_t j = (size_t)(k + 1);
    if (k == 0 || k == 2 || k == 3) { hide_subtree(m, j, true); continue; }   // the hours and their colon
    if (k == 1) continue;
    if (j < timer_texanims_.size() && timer_texanims_[j]) m.apply_tex_anim(archive_, timer_texanims_[j], (int)j, (float)(value[k] & 0xFF));
  }
  m.reset_pose();
  m.pose()[0].pos[0] = timer_pos_[0]; m.pose()[0].pos[1] = timer_pos_[1]; m.pose()[0].pos[2] = timer_pos_[2];
  m.compute();
  m.draw(c, v);
}

// One start sign at `frame`: its joint and material animations at the frame they have reached,
// shown until they are played through.
void MatchHud::draw_sign(Canvas& c, const View3D& v, Sign& sg, int32_t frame) {
  if (!sg.model || sg.end <= 0.0f) return;
  float t = (float)(frame - sg.start + 1);
  if (sg.stays) t = std::min(t, sg.end);
  else if (t >= sg.end) return;
  if (t < 1.0f) return;
  HsdModel& m = *sg.model;
  reset_hidden(m);
  m.reset_pose();
  apply_anim_joint(archive_, sg.anim, t, m, false);
  if (sg.matanim) m.apply_texture_animation(archive_, sg.matanim, t);
  m.compute();
  m.draw(c, v);
}

// The HUD's camera (ScInfDmg's): a perspective one of its own, over the whole picture.
View3D MatchHud::view(float x, float y, float w, float h) const {
  View3D v;
  v.x = x; v.y = y; v.w = w; v.h = h;
  v.view = View3D::look_at(eye_, interest_);
  v.fov_y = fov_;
  v.aspect = aspect_;
  v.near_z = near_;
  v.far_z = far_;
  if (!lights_.empty()) v.lights = &lights_;
  return v;
}

void MatchHud::draw(Canvas& c, float x, float y, float w, float h, int32_t frame) {
  if (!loaded_ || !frames_) return;
  follow(frame);
  const View3D v = view(x, y, w, h);
  draw_timer(c, v, std::min(frame, end_at_));
  for (Player& p : players_) {
    draw_damage(c, v, p, frame);
    draw_stocks(c, v, p, frame);
  }
  for (Sign& sg : signs_) draw_sign(c, v, sg, frame);
  for (int port = 0; port < 4; ++port) draw_magnify(c, v, port);
}

void MatchHud::set_magnify(int port, bool on, int sx, int sy) {
  if (port < 0 || port >= 4) return;
  mag_[port].on = on && lupe_ && mag_[port].image;
  mag_[port].sx = sx;
  mag_[port].sy = sy;
}

// ifMagnify_802FB8C0 and _802FB73C: the bubble where the line from the screen's middle to the
// fighter meets the edge (a 505.4 by 325.4 box about the middle), in the HUD's units (x 0.09125,
// y 0.1 a pixel), its ring (joint 1) turned to point at the fighter; ring and disc in the emblem's
// colour (ifMagnify_802FC3C0), the disc showing the fighter's picture.
void MatchHud::draw_magnify(Canvas& c, const View3D& v, int port) {
  const Magnify& mg = mag_[port];
  if (!mg.on || !lupe_ || lupe_->joints().size() < 3) return;
  const float dx = (float)mg.sx - 320.0f, dy = 240.0f - (float)mg.sy;
  constexpr float kW = 252.7f, kH = 162.7f, kSlope = 0.6438463926f;
  float ox = 0, oy = 0;
  if (dx == 0.0f) {
    oy = dy > 0.0f ? kH : -kH;
  } else {
    const float slope = dy / dx;
    if (slope >= kSlope || slope <= -kSlope) {
      oy = dy > 0.0f ? kH : -kH;
      ox = std::clamp(oy * dx / dy, -kW, kW);
    } else {
      ox = dx > 0.0f ? kW : -kW;
      oy = std::clamp(ox * dy / dx, -kH, kH);
    }
  }
  HsdModel& m = *lupe_;
  m.reset_pose();
  for (auto& j : m.joints()) j.hidden = (j.flags & (1u << 4)) != 0;   // JOBJ_HIDDEN as made
  auto& pose = m.pose();
  pose[0].pos[0] = ox * 0.09125f;
  pose[0].pos[1] = oy * 0.1f;
  pose[0].pos[2] = 0.0f;
  pose[1].rot[2] = std::atan2(dy, dx);
  const uint8_t* rgb = nullptr;
  for (const Player& p : players_) if (p.port == port) rgb = p.emblem_rgb;
  if (rgb) { m.set_mesh_diffuse(1, 0, rgb); m.set_mesh_diffuse(2, 0, rgb); }
  m.set_texture_image(2, 0, mg.image);
  m.compute();
  m.draw(c, v);
}

}  // namespace launcher
