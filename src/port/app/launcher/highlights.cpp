// The match's highlights on the results screen: see highlights.h. The second half is the replay preview's part of it.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "highlights.h"
#include <algorithm>
#include <cmath>
#include "launcher.h"
#include "menu_sounds.h"

namespace launcher {

namespace {
constexpr int32_t kBefore = 300, kLeast = 170, kAfter = 40, kAfterLast = 70;   // frames around a KO; kLeast: when the one before it ends late
constexpr int32_t kLeadIn = 45;                                 // before the first hit of what led to it
constexpr int32_t kLead = 600;                                  // the furthest back that goes
constexpr int32_t kLastJoin = 240, kJoin = 150;                 // the longest from the last combo to the KO, and between two combos
constexpr int32_t kLongest = 230, kLongestCombo = 720;          // a star KO's flight included; a combo
constexpr float kBigCombo = 25;                                 // damage: shown before a KO nothing led to
constexpr int32_t kComboGap = 90;                               // frames without a hit that end the finishing combo

bool dying(int action) { return action >= 0 && action <= 0x0A; }    // Dead*: 3 to 0xA into the background or the screen
bool flying(int action) { return action >= 3 && action <= 0x0A; }
}  // namespace

std::vector<Highlight> pick_highlights(const replay::Frames& fr, const replay::Summary& s, const std::vector<replay::Combo>& combos) {
  // need: the latest frame it may begin on. rank: 0 the last KO, 1 a KO a combo led to, 2 a big combo, 3 a KO, 4 a smaller combo.
  struct Pick { Highlight h; int32_t need = 0; float damage = 0; int rank = 3; };
  std::vector<Pick> all;
  std::vector<char> used(combos.size());   // shown as what led to a KO
  for (int port = 0; port < 4; ++port) {
    if (!s.players[port].present) continue;
    for (int32_t f = std::max(1, fr.first + 1); f <= fr.last; ++f) {
      const replay::FighterFrame* now = fr.at(port, 0, f);
      const replay::FighterFrame* was = fr.at(port, 0, f - 1);
      if (!now || !was || !dying(now->action) || dying(was->action)) continue;
      const int by = now->last_hit_by;
      if (by < 0 || by > 3 || by == port || !s.players[by].present) continue;
      if (s.teams && s.players[by].team == s.players[port].team) continue;
      // The finishing hits, their damage, and where this stock began.
      int32_t opened = f, last = f, born = fr.first;
      float damage = 0;
      bool going = true;
      for (int32_t g = f; g > fr.first && f - g <= kLead; --g) {
        const replay::FighterFrame* a = fr.at(port, 0, g);
        const replay::FighterFrame* b = fr.at(port, 0, g - 1);
        if (!a || !b || dying(b->action)) { born = g; break; }
        if (last - g > kComboGap) going = false;
        if (!going || a->percent <= b->percent) continue;
        opened = g;
        damage += a->percent - b->percent;
        last = g;
      }
      // The stock goes as the fighter dies, or at the end of a flight into the background.
      int32_t lost = f;
      for (int32_t g = f; g <= std::min(fr.last, f + kLongest); ++g) {
        const replay::FighterFrame* a = fr.at(port, 0, g);
        if (a && a->stocks >= was->stocks) continue;
        lost = g;
        break;
      }
      // What led to it: the last combo before it, and the ones just before that one with no hit back between them.
      size_t moves = 0;
      float led = 0;
      int32_t start = lost + 1;
      for (size_t i = combos.size(); i-- > 0;) {
        const replay::Combo& k = combos[i];
        if (k.start >= start || k.end > lost + 1) continue;
        if (k.attacker == port && k.defender == by && moves) break;   // the other's turn
        if (k.defender != port) continue;
        if (k.attacker != by || start - k.end > (moves ? kJoin : kLastJoin) || k.start < born || f - k.start > kLead) break;
        start = k.start;
        moves += k.moves.size();
        led += k.end_percent - k.start_percent;
        used[i] = 1;
      }
      if (moves) { opened = std::min(opened, start); damage = std::max(damage, led); }
      Pick k;
      k.h.by = by;
      k.h.who = port;
      k.h.ko = lost;
      k.need = std::min(f - kLeast, opened - kLeadIn);
      k.h.from = std::min(f - kBefore, k.need);
      k.h.to = std::min(std::max(f, flying(now->action) ? lost : f) + kAfter, f + kLongest);   // a star KO's flight and star
      k.damage = damage;
      k.rank = moves >= 2 ? 1 : 3;
      all.push_back(k);
    }
  }
  std::stable_sort(all.begin(), all.end(), [](const Pick& a, const Pick& b) { return a.h.ko < b.h.ko; });
  if (!all.empty()) {
    all.back().h.to += kAfterLast - kAfter;
    all.back().rank = 0;
  }
  for (size_t i = 0; i < combos.size(); ++i) {
    const replay::Combo& k = combos[i];
    if (k.killed || used[i] || !k.highlight()) continue;
    Pick p;
    p.h.by = k.attacker;
    p.h.who = k.defender;
    p.h.ko = k.end;
    p.h.hits = k.hits();
    p.damage = k.end_percent - k.start_percent;
    p.h.damage = (int)std::lround(p.damage);
    p.h.from = p.need = std::max(k.start - kLeadIn, k.end - kLongestCombo);
    p.h.to = std::min(k.end + kAfter, fr.last);
    p.rank = p.damage >= kBigCombo ? 2 : 4;
    all.push_back(p);
  }
  std::stable_sort(all.begin(), all.end(), [](const Pick& a, const Pick& b) { return a.rank != b.rank ? a.rank < b.rank : a.damage > b.damage; });
  std::vector<Pick> kept;
  int others = 0;
  for (const Pick& p : all) {
    if ((int)kept.size() == kHighlightsMost) break;
    if (p.h.hits && ++others > kHighlightsCombos) continue;
    kept.push_back(p);
  }
  std::stable_sort(kept.begin(), kept.end(), [](const Pick& a, const Pick& b) { return a.h.ko < b.h.ko; });
  std::vector<Highlight> out;
  for (Pick& k : kept) {
    if (!out.empty()) k.h.from = std::max(k.h.from, std::min(k.need, out.back().to + 1));   // not twice what was just seen
    k.h.from = std::max(k.h.from, std::max(fr.first, 0));
    if (k.h.length() > HighlightReel::kFadeIn + HighlightReel::kFadeOut + HighlightReel::kBlack) out.push_back(k.h);
  }
  return out;
}

namespace { float soft(float u) { u = std::min(1.0f, std::max(0.0f, u)); return u * u * (3 - 2 * u); } }

int32_t HighlightReel::frame() const { return list_[index_].from + at_; }
float HighlightReel::bright() const {
  const int32_t left = list_[index_].length() - at_;
  return soft((float)at_ / kFadeIn) * soft((float)(left - kBlack) / kFadeOut);
}
void HighlightReel::step() {
  if (list_.empty() || ++at_ < list_[index_].length()) return;
  at_ = 0;
  index_ = (index_ + 1) % list_.size();
}
int32_t HighlightReel::coming() const {
  return list_[index_].length() - at_ <= kBlack ? list_[(index_ + 1) % list_.size()].from : INT32_MIN;
}

// ---- the replay preview: the finished match loaded whole (its effects, camera and HUD too), any frame of it drawn ----
bool Menu::highlights_load(Canvas& c, const std::vector<uint8_t>& stream, std::vector<Highlight>& list,
                           const std::vector<replay::Combo>& combos) {
  list.clear();
  preview_frames_ = replay::Frames{};
  live_ = std::make_unique<replay::LiveFrames>();   // (preview_frame() is live_shown_ while there is one)
  live_->set_target(&preview_frames_);
  live_->append(stream.data(), stream.size());
  if (!live_->started() || live_->broken() || preview_frames_.last <= preview_frames_.first) return false;
  const replay::Summary& r = live_->summary();
  list = pick_highlights(preview_frames_, r, combos);
  if (list.empty()) return false;
  // The frames after the match's last one, as the game shows them: the fighters and the clock stand still, the effects run
  // on under "Game!".
  preview_hud_.set_end(INT32_MAX, false);
  int32_t to = preview_frames_.last;
  for (const Highlight& h : list) to = std::max(to, h.to);
  if (const int32_t more = to - preview_frames_.last; more > 0) {
    preview_hud_.set_end(preview_frames_.last, r.end_method == 1);
    const size_t have = (size_t)(preview_frames_.last - preview_frames_.first + 1);   // (the live reader keeps empty ones after them)
    const auto hold = [&](auto& v) {
      if (v.size() < have) return;
      const auto end = v[have - 1];
      v.resize(have);
      v.resize(have + (size_t)more, end);
    };
    for (auto& port : preview_frames_.fighters) for (auto& v : port) hold(v);
    hold(preview_frames_.items);
    hold(preview_frames_.seeds);
    preview_frames_.last = to;
  }
  const std::vector<uint8_t> none((size_t)kLiveUnder * kLiveUnder * 4);
  highlights_under_ = c.upload(none.data(), none.size(), kLiveUnder, kLiveUnder, RGBA8);
  if (!highlights_under_) return false;
  if (env_.dol_read) font_.load(c, env_.dol_read);   // the tabs' letters and stock icons
  load_stock_icons(c);
  load_timeline_art(c);
  load_preview_match(c, r, false);
  if (!preview_ok_) return false;
  if (!r.teams && env_.lobby.port_color)   // a lobby room's players' own colours, as their match had them
    for (int port = 0; port < 4; ++port) preview_hud_.set_player_color(port, env_.lobby.port_color(port));
  live_shown_ = list.front().from;
  highlights_seek(live_shown_);   // (and posed: the first pose is the longest)
  return true;
}

void Menu::highlights_seek(int32_t frame) const {
  preview_effects_.seek(frame, preview_frames_.first);
  preview_stage_.update((float)(frame - preview_frames_.first));
  pose_preview(frame, prepared_shown_);   // (the hair and cloth catch up)
}

void Menu::highlights_draw(Canvas& c, float x0, float y0, float x1, float y1, int32_t frame, float bright) const {
  if (!preview_ok_ || bright <= 0) { c.rect(x0, y0, x1, y1, Color(0, 0, 0)); return; }
  live_shown_ = std::min(std::max(frame, preview_frames_.first), preview_frames_.first + (int32_t)preview_views_.size() - 1);
  // The shadows' pictures need more room than the window has: drawn over a part of the game's picture that is put back.
  c.copy_picture(0, 0, kShadowSize, kShadowSize, highlights_under_);
  pose_preview(live_shown_, prepared_shown_);
  preview_stage_.update((float)(live_shown_ - preview_frames_.first));
  draw_shadows(c, live_shown_, prepared_shown_, 0, 0, prepared_shadows_);
  prepared_frame_ = live_shown_;
  c.image(highlights_under_, 0, 0, (float)kShadowSize, (float)kShadowSize, 0, 0, 1, 1);
  live_paint(c, x0, y0, x1, y1);
  if (bright < 1) c.rect(x0, y0, x1, y1, Color(0, 0, 0).alpha(1 - bright));
}

// ---- the big window's tabs: the replay page's timeline (launcher.cpp) on this match, and the page's picture ----
void Menu::results_match(const replay::Stats* stats) {
  if (stats) stats_ = *stats;
  else { stats_ = replay::Stats{}; stats_.summary = live_->summary(); }
  timeline_results_ = true;
  timeline_kept_ = settings_.timeline_simple;
  timeline_close();
}

void Menu::results_file(const std::string& path, const std::string& practice) {
  practice_refusal_ = practice;
  if (stats_.summary.path == path) return;
  stats_.summary.path = preview_path_ = path;   // (the frames shown are this file's)
}

void Menu::results_tick(bool waits) {
  constexpr double kFrame = 1.0 / 60.0;
  time_ += kFrame;
  if (waits && timeline_playing_) timeline_since_ += kFrame;
}

void Menu::timeline_open(int by, int who, int32_t ko) {
  reset_timeline();
  replay_tab_ = 3;
  replay_message_.clear();
  view_time_ = time_;
  int32_t best = 190;
  for (size_t i = 0; i < moments_.size(); ++i) {
    const Moment& m = moments_[i];
    if (m.combo < 0) continue;
    const replay::Combo& k = stats_.combos[(size_t)m.combo];
    if (k.attacker != by || k.defender != who || std::abs(k.end - ko) >= best) continue;
    best = std::abs(k.end - ko);
    moment_ = (int)i;
    timeline_cursor_ = std::max(m.at(), replay::kFirstFrame);
  }
  if (best == 190) { moment_ = -1; timeline_cursor_ = std::max(ko - 120, replay::kFirstFrame); }
}

void Menu::timeline_close() {
  timeline_playing_ = cut_ = use_ = false;
  replay_tab_ = 0;
  if (timeline_kept_ != settings_.timeline_simple && env_.save) env_.save();   // (how Z left it)
  timeline_kept_ = settings_.timeline_simple;
}

Outcome Menu::timeline_step(const Buttons& in, bool* back) {
  const bool busy = cut_ || use_;
  const Outcome o = update_timeline(in);
  if (o != Outcome::None || !in.b || busy) return o;
  if (timeline_zoom_ <= 0) { *back = true; return o; }
  timeline_zoom_ = 0;
  if (env_.sound) env_.sound(kSoundBack);
  return o;
}

namespace {
constexpr float kPicX0 = 150, kPicX1 = 490, kPicY0 = 52, kPicY1 = 307;   // the match over the lanes
constexpr float kLanesUp = 16;                                          // the lanes, higher than on the page (inside the card)
}  // namespace

void Menu::timeline_draw(Canvas& c, int32_t frame, bool ready, const Texture* held, const Texture* keep, const Texture& card,
                         float alpha) const {
  if (alpha <= 0) return;
  if (ready) {
    highlights_draw(c, kPicX0, kPicY0, kPicX1, kPicY1, frame, alpha);
    if (keep) c.copy_picture((int)kPicX0, (int)kPicY0, kHeldW, kHeldH, *keep);
  } else if (held) {
    c.image(*held, kPicX0, kPicY0, kPicX1, kPicY1, 0, 0, 1, (kPicY1 - kPicY0) / kHeldH, Color().alpha(alpha));
  }
  timeline_card_ = card;
  lean_ = 0;
  Xform2D up;
  up.ty = -kLanesUp;
  up.alpha = alpha;
  c.set_transform(up);
  draw_timeline_page(c);
  c.set_transform(Xform2D());
  results_message(c, 308, alpha);
  lean_ = 1;
}

void Menu::results_message(Canvas& c, float y, float alpha) const {
  if (replay_message_.empty() || time_ - replay_message_time_ >= 4.0) return;
  float px = 13;
  while (px > 8 && text_width(replay_message_, px) > 440) px -= 0.5f;
  const float w = text_width(replay_message_, px) * 0.5f + 10;
  c.rect(320 - w, y, 320 + w, y + 17, Color(8, 8, 14, 230).alpha(0.9f * alpha));
  text(c, 320 - w + 10, y + 8.5f - px * 0.55f, px, Color(255, 214, 90).alpha(alpha), replay_message_, 0);
}

void Menu::results_page_load(Canvas& c) {
  std::vector<uint8_t> file;
  Archive menu;
  if (env_.disc_file && env_.disc_file("MnMaAll.usd", file) && menu.load(std::move(file))) art_.load(c, menu);
  load_title(c);
  load_portraits(c);
  portraits_since_ = time_ - 10;   // (standing, their entrance over)
}

void Menu::results_page_picture(Canvas& c, const Texture& into, const Texture& under) const {
  c.copy_picture(0, 0, 640, 480, under);
  c.clear_depth();
  c.rect(0, 0, 640, 480, Color(0, 0, 0));
  draw_background(c);
  draw_replay(c);
  c.copy_picture(0, 0, 640, 480, into);
  c.set_transform(Xform2D());
  c.image(under, 0, 0, 640, 480, 0, 0, 1, 1);
}

}  // namespace launcher
