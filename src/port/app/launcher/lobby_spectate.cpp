// The spectate window's steps (lobby_spectate.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_spectate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace launcher::spectate {

float ease(float u) { u = std::clamp(u, 0.0f, 1.0f); return u * u * (3 - 2 * u); }
float out(float u) { u = 1 - std::clamp(u, 0.0f, 1.0f); return 1 - u * u * u; }
std::string clock(int32_t frame) {
  const int s = std::max(0, (frame - kFirst) / 60);
  char b[24];
  std::snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
  return b;
}

void Show::open() {
  const uint32_t seen = seen_, n = order_.n;
  *this = Show();
  seen_ = seen;
  order_.n = n;
  state_ = Opening;
}

void Show::shut() {
  if (state_ == Off || state_ == Shutting) return;
  shut_after_ = match_ != 0 && tune_ > kScan ? kOff : 0;   // the match is switched off first
  if (shut_after_ && off_ == 0) off_ = 1;
  over_ = false;
  state_ = Shutting;
  t_ = 0;
  bar_on_ = drag_ = false;
}

void Show::fade_out(Ask then) {
  if (fade_ > 0 || state_ == Off) return;
  fade_ = 1;
  then_ = then;
  bar_on_ = drag_ = false;
}

void Show::go(int32_t frame) {
  frame = std::clamp(frame, kFirst, live_);
  if (frame >= live_ - kBehind) { to_live(); return; }
  now_ = frame;
  order_.follow = false;
  order_.to = frame;
  ++order_.n;
  jumped_ = true;
}

void Show::to_live() {
  const bool was = !order_.follow || order_.paused;
  order_.paused = false;
  order_.follow = true;
  now_ = live_;
  if (!was) return;
  ++order_.n;
  jumped_ = true;
}

float Show::opened() const {
  if (state_ == Opening) return (float)t_ / kOpen;
  if (state_ == Shutting) return 1 - std::clamp((float)(t_ - shut_after_) / kShut, 0.0f, 1.0f);
  return state_ == On ? 1.0f : 0.0f;
}
float Show::height() const {
  if (state_ == Opening) return out((float)t_ / kOpen);
  if (state_ == Shutting) return 1 - ease((float)(t_ - shut_after_) / kShut);
  return state_ == On ? 1.0f : 0.0f;
}
float Show::black() const { return std::min(1.0f, (float)fade_ / kFade); }
float Show::x_of(int32_t frame) const {
  return kTrackX0 + (kTrackX1 - kTrackX0) * std::clamp((float)(frame - kFirst) / (float)std::max(1, live_ - kFirst), 0.0f, 1.0f);
}
int32_t Show::frame_at(float x) const {
  return kFirst + (int32_t)((float)(live_ - kFirst) * std::clamp((x - kTrackX0) / (kTrackX1 - kTrackX0), 0.0f, 1.0f));
}

Ask Show::step(const Keys& k, const Sees& s) {
  if (state_ == Off) return Ask::None;
  ++t_;
  if (state_ == Opening && t_ >= kOpen) { state_ = On; t_ = 0; waited_ = 0; }
  if (fade_ > 0 && ++fade_ >= kFade + kBlack) {   // held black: what follows takes the picture from here
    fade_ = kFade + kBlack;
    const Ask a = then_;
    then_ = Ask::None;
    if (a != Ask::None) return a;
  }

  // ---- the match: found, loaded, over
  live_ = std::max(s.live, kFirst);
  if (match_ == 0) {
    if (s.match != 0 && s.match != seen_ && state_ != Shutting) {
      match_ = seen_ = s.match;
      tune_ = lock_ = late_ = 0;
      dark_ = state_ == On && (waited_ > 0 || vic_ > 0) ? 1 : 0;
      clips_.clear();
      saved_ = 0;
      order_.paused = false;
      order_.follow = true;
      jumped_ = false;
      now_ = live_;
    } else if (state_ == On && vic_ > 0) {
      ++vic_;
      if (vic_out_ > 0 ? ++vic_out_ > kVictoryOut : vic_ >= kVictory && !s.on_results) {
        if (vic_out_ == 0) vic_out_ = 1;
        else { base_ = vic_; vic_ = vic_out_ = waited_ = 0; }
      }
    } else if (state_ == On) ++waited_;
  } else {
    if (s.match != match_ && off_ == 0 && state_ != Shutting) {   // the match is over: off, then the wait says who won
      off_ = 1;
      over_ = true;
      bar_on_ = drag_ = false;
      order_.paused = false;
      order_.follow = true;
    }
    if (off_ == 0 && state_ != Shutting) {
      if (dark_ > 0 && dark_ < kDark) ++dark_;
      else {
        dark_ = vic_ = vic_out_ = base_ = 0;
        ++tune_;
        if (lock_ > 0 || (tune_ >= kReady && s.loaded)) ++lock_;
      }
      // A jump that takes a while: the scan again until the match is there.
      late_ = lock_ >= kLock && !s.loaded ? late_ + 1 : 0;
      if (late_ > 24) { tune_ = kScan; lock_ = late_ = 0; }
    }
  }
  if (off_ > 0) {
    ++off_;
    if (over_ && off_ > 22) {
      over_ = false;
      off_ = 0;
      match_ = 0;
      waited_ = base_ = vic_out_ = 0;
      vic_ = s.won && state_ == On ? 1 : 0;
    }
  }
  if (state_ == Shutting && t_ >= shut_after_ + kShut + 1) {
    state_ = Off;
    match_ = 0;
    off_ = 0;
    return Ask::Close;
  }

  // ---- where the timeline is
  if (s.loaded) jumped_ = false;
  if (match_ != 0 && !jumped_ && !drag_) now_ = order_.follow && !order_.paused ? live_ : s.now;
  if (!order_.follow && !order_.paused && !jumped_ && match_ != 0 && now_ >= live_ - 2) order_.follow = true;   // caught up by itself
  if (s.clips > clips_.size() && match_ != 0) { clips_.push_back(s.clip); saved_ = 110; }
  if (saved_ > 0) --saved_;

  // ---- the buttons and the mouse
  Ask ask = Ask::None;
  const bool can = state_ == On && off_ == 0 && fade_ == 0;
  hover_ = INT32_MIN;
  const bool moved = k.mouse && (std::fabs(k.mx - mx_) > 0.5f || std::fabs(k.my - my_) > 0.5f);
  still_ = !k.mouse ? 1 << 20 : moved || k.down ? 0 : std::min(still_ + 1, 1 << 20);
  mx_ = k.mx;
  my_ = k.my;
  bool mouse = false;
  if (usable()) {
    const bool inside = k.mouse && k.mx > kX0 + kB && k.mx < kX1 - kB && k.my > kY0 + kB && k.my < kY1 - kB;
    const bool track = inside && k.my > kBarY0 - 8 && k.my < kBarY1 + 8;
    mouse = drag_ || (inside && still_ < 150);
    if (track && k.mx >= kTrackX0 && k.mx <= kTrackX1) hover_ = frame_at(k.mx);
    if (k.down && !was_down_ && track) {
      if (k.mx > kTrackX1 + 6) to_live();
      else drag_ = true;
    }
    if (drag_) {
      const int32_t at = frame_at(k.mx);
      now_ = hover_ = at;
      if (!k.down) { drag_ = false; go(at); }
    }
  } else {
    drag_ = false;
  }
  was_down_ = k.down;
  if (can && k.train && !s.asked) { fade_out(Ask::Train); return Ask::None; }   // while a notice asks for these buttons they answer it
  if (can && k.y && !bar_on_ && s.can_line) ask = Ask::Line;
  else if (usable() && k.clip) ask = Ask::Clip;
  else if (usable() && k.x) {
    bar_on_ = !bar_on_;
    if (!bar_on_ && order_.paused) { if (behind()) order_.paused = false; else to_live(); }
  } else if (usable() && bar_on_ && (k.left || k.right)) go(now_ + (k.right ? kStep : -kStep));
  else if (usable() && bar_on_ && k.a) {
    if (!order_.paused) { order_.paused = true; order_.follow = false; order_.to = now_ = s.now; }
    else if (behind()) order_.paused = false;
    else to_live();
  } else if (can && k.b) {
    if (usable() && (behind() || order_.paused)) to_live();
    else if (usable() && bar_on_) bar_on_ = false;
    else shut();
  }
  const bool want = off_ == 0 && fade_ == 0 && lock_ >= kLock && (bar_on_ || order_.paused || mouse);
  bar_ = std::clamp(bar_ + (want ? 1 : -1), 0, 8);
  return ask;
}

static std::string contest_name(const Room::Contest& c) {
  for (const Room::Contest::Row& w : c.rows) if (w.who.port == c.who) return w.who.name;
  return "";
}
std::string contest_title(const Room::Contest& c) {
  static const char* const kDo[4] = {"Choosing the events", "Choosing the fighter", "Voting on the next event", "Drawing the next event"};
  if (c.state < 4) return kDo[c.state < 0 ? 0 : c.state];
  if (c.state < 7) return c.event;
  const std::string who = contest_name(c);
  return who.empty() ? "The contest is over" : who + " wins";
}
static std::string contest_status(const Room::Contest& c) {
  const std::string who = contest_name(c);
  switch (c.state) {
    case 0: return "The contest is being set up";
    case 1: return "One fighter for everyone";
    case 2: return "The players are voting";
    case 3: return "The next event is coming";
    case 4: return who.empty() ? "The next turn is coming" : who + "'s turn";
    case 5: return "Everyone is playing";
    case 6: return "The event is over";
    default: return "The contest is over";
  }
}
std::string status(const Room& r) {
  if (r.phase == 2 && r.contest.on && !r.lost) return contest_status(r.contest);
  if (r.on_results) return "The players are on the results";
  if (r.phase == 2 && r.lost) return "Reconnecting to the match";
  if (r.phase == 2) return r.special == 15 ? "A Stadium contest is on" : "The match is starting";
  if (r.phase == 1) return r.strikes > 0 ? "Picking the stage, " + std::to_string(r.strikes) + " left" : "Picking the stage";
  if (r.ports.size() < 2) return "Waiting for players";
  int n = 0;
  std::string who;
  for (const Room::Port& p : r.ports) if (!p.ready) { ++n; who = p.me ? "you" : p.name; }
  if (n > 1) return "Waiting for " + std::to_string(n) + " players";
  return n == 1 ? "Waiting for " + who : "The match is starting";
}
bool is_ready(const Room& r) {
  for (const Room::Port& p : r.ports) if (p.me && p.ready) return true;
  return false;
}
bool can_ready(const Room& r) { return r.phase == 0 && (r.seat == Room::Plays || r.seat == Room::SitsOut) && !is_ready(r); }
std::string line(const Room& r, int t) {
  if (!r.note.empty()) return r.note;
  if (r.phase == 0 && (t >> 7 & 1)) {
    if (can_ready(r)) return "L+R+A: Ready";
    bool all = r.ports.size() > 1;
    for (const Room::Port& p : r.ports) all &= p.ready;
    if (is_ready(r) && !all) return "L+R+B: Not ready";
  }
  return status(r);
}

}  // namespace launcher::spectate
