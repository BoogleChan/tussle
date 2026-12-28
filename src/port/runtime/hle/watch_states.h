// States of a match being watched, for looking back in it (source_host.cpp spect_gate): the first whole, each later one
// only the 4 KB pieces that are no longer as in the first. Any of them can be returned to at any time, in any order, and
// the others stay. When there are too many every other one goes and they are kept half as often. The memory they cover is
// a rollback snapshot's (native_savestate.h). Tested by tests/watch_states_test.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>
#include "native_savestate.h"

namespace watch_states {

class States {
 public:
  static constexpr uint32_t kPiece = 4096;
  static constexpr size_t kMost = 48;
  void begin(const std::vector<native_savestate::Span>& spans) {
    clear();
    for (const native_savestate::Span& s : spans)
      for (uint32_t at = 0; at < s.size; at += kPiece) {
        pieces_.push_back({s.address + at, std::min(kPiece, s.size - at), covered_});
        covered_ += std::min(kPiece, s.size - at);
      }
  }
  void clear() { *this = States(); }
  bool active() const { return !pieces_.empty(); }
  size_t kept() const { return states_.size(); }
  size_t bytes() const { size_t n = base_.size(); for (const State& s : states_) n += s.bytes.size(); return n; }
  int32_t every() const { return every_; }
  // The frame of the newest state at or before `frame`; false: none.
  bool at_or_before(int32_t frame, int32_t* found) const {
    bool any = false;
    for (const State& s : states_) if (s.frame <= frame && (!any || s.frame > *found)) { *found = s.frame; any = true; }
    return any;
  }
  // Time for another: none is kept within every() before or after this frame.
  bool due(int32_t frame) const {
    if (!active()) return false;
    for (const State& s : states_) if (frame - s.frame < every_ && s.frame - frame < every_) return false;
    return true;
  }
  void keep(int32_t frame) {
    if (!active()) return;
    for (const State& s : states_) if (s.frame == frame) return;
    if (states_.size() >= kMost) thin();
    State s;
    s.frame = frame;
    if (base_.empty()) {
      base_.resize(covered_);
      each([&](size_t i) { std::memcpy(&base_[pieces_[i].at], pieces_[i].address, pieces_[i].size); });
      states_.push_back(std::move(s));
      return;
    }
    std::vector<uint8_t> differs(pieces_.size());
    each([&](size_t i) { differs[i] = std::memcmp(&base_[pieces_[i].at], pieces_[i].address, pieces_[i].size) != 0; });
    size_t n = 0;
    for (size_t i = 0; i < pieces_.size(); ++i) if (differs[i]) { s.pieces.push_back((uint32_t)i); n += pieces_[i].size; }
    s.bytes.reserve(n);
    for (const uint32_t i : s.pieces) s.bytes.insert(s.bytes.end(), pieces_[i].address, pieces_[i].address + pieces_[i].size);
    states_.push_back(std::move(s));
  }
  // The game's memory as it was before that frame.
  bool restore(int32_t frame) const {
    for (const State& s : states_) {
      if (s.frame != frame) continue;
      std::vector<const uint8_t*> from(pieces_.size());
      for (size_t i = 0; i < pieces_.size(); ++i) from[i] = &base_[pieces_[i].at];
      size_t at = 0;
      for (const uint32_t i : s.pieces) { from[i] = &s.bytes[at]; at += pieces_[i].size; }
      // Only what differs is written: pages nobody changed stay untouched.
      each([&](size_t i) { if (std::memcmp(pieces_[i].address, from[i], pieces_[i].size) != 0) std::memcpy(pieces_[i].address, from[i], pieces_[i].size); });
      return true;
    }
    return false;
  }

 private:
  struct Piece { uint8_t* address; uint32_t size; size_t at; };
  struct State { int32_t frame = 0; std::vector<uint32_t> pieces; std::vector<uint8_t> bytes; };
  void thin() {   // the first stays (the frames before the others are reached from it)
    std::sort(states_.begin(), states_.end(), [](const State& a, const State& b) { return a.frame < b.frame; });
    std::vector<State> left;
    for (size_t i = 0; i < states_.size(); i += 2) left.push_back(std::move(states_[i]));
    states_ = std::move(left);
    every_ *= 2;
  }
  // Over every piece, on up to four threads (one core can't use all of the memory's speed).
  template <class F> void each(const F& f) const {
    const size_t n = pieces_.size(), threads = std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 4);
    std::vector<std::thread> t;
    for (size_t k = 1; k < threads; ++k) t.emplace_back([&, k] { for (size_t i = n * k / threads; i < n * (k + 1) / threads; ++i) f(i); });
    for (size_t i = 0; i < n / threads; ++i) f(i);
    for (std::thread& x : t) x.join();
  }
  std::vector<Piece> pieces_;
  std::vector<State> states_;
  std::vector<uint8_t> base_;
  size_t covered_ = 0;
  int32_t every_ = 600;   // 10 seconds
};

}  // namespace watch_states
