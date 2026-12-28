// The match's highlights on the results screen (docs/results-highlights-2026-12-21.md): which KOs and combos are shown, and the reel
// they play in. No drawing, game or file code here (tests/highlights_test.cpp): the replay preview draws them
// (Menu::highlights_*), the Native engine's results screen says where (MuHostApi::results).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <vector>
#include "replay_library.h"

namespace launcher {

struct Highlight {
  int by = 0, who = 0;           // ports: who KO'd whom, or whose combo on whom
  int32_t ko = 0;                // the frame the stock was lost, or the combo ended (the caption's time)
  int hits = 0;                  // a combo that took no stock: its hits and damage; 0: a KO
  int damage = 0;
  int32_t from = 0, to = 0;      // the frames shown, both included
  int32_t length() const { return to - from + 1; }
};

inline constexpr int kHighlightsMost = 5;

inline constexpr int kHighlightsCombos = 2;   // of them, combos that took no stock

// The match's highlights in its order, five at most: the last KO always; then the KOs a combo led to, the most damage first;
// then the biggest combos that took no stock; then the other KOs. A KO is shown from the beginning of what led to it.
// Self-destructs and a teammate's KOs are left out. Empty: nothing to show. The last KO may go on past the match's last
// frame ("Game!"). combos: replay::Stats::combos (empty: the KOs alone, by their last hits).
std::vector<Highlight> pick_highlights(const replay::Frames& frames, const replay::Summary& summary,
                                       const std::vector<replay::Combo>& combos);

// The reel: each highlight fades in, plays and fades out, a breath of black between them, then from the first again.
class HighlightReel {
public:
  static constexpr int kFadeIn = 14, kFadeOut = 24, kBlack = 6;
  explicit HighlightReel(std::vector<Highlight> list = {}) : list_(std::move(list)) {}
  bool empty() const { return list_.empty(); }
  size_t count() const { return list_.size(); }
  const Highlight& now() const { return list_[index_]; }
  int32_t frame() const;         // the match's frame to show
  float bright() const;          // 0 black, 1 the picture as it is
  void step();                   // one frame on
  void restart() { at_ = 0; }    // the one shown, from its beginning
  // The next highlight's first frame while the black before it lasts, else INT32_MIN: what can be got ready unseen.
  int32_t coming() const;
  bool last_frame() const { return at_ + 1 >= list_[index_].length(); }
private:
  std::vector<Highlight> list_;
  size_t index_ = 0;
  int32_t at_ = 0;
};

}  // namespace launcher
