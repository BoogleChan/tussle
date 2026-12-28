// The character select in small, for Cosmetics > Character select: Melee's own select (MnSlChr's models, tour_kit.h),
// with four coins moving about by themselves, in Melee's style or in Smash 64's, where the fighter stands in the door
// in its portrait's place (the game's: src/sourceport/game/shim/mu_css64.c, whose numbers these are).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <memory>

#include "fighter_model.h"
#include "tour_kit.h"

namespace launcher {

class SelectPreview {
public:
  explicit SelectPreview(const FighterFiles& files) : files_(files) {}
  // Over the box, whatever the page's transform. style: 0 Melee, 1 Smash 64. pose: Settings::css_pose. time: seconds.
  void draw(Canvas& c, float x0, float y0, float x1, float y1, int style, int pose, double time);
  bool showing() const { return tried_; }
  void close(Canvas& c);                                   // its models' memory back

private:
  struct Actor { std::unique_ptr<FighterModel> model; bool tried = false; };
  struct Port {
    int at = 0, wait = 0, moves = 0;                       // which of its two fighters is under its coin
    bool held = true, front = false, win = false;
    float x = 0, y = 0, angle = 0, idle = 0, frame = 0, blend = 1;
    int pose = 0;
  };
  void load(Canvas& c);
  void step(int pose);
  void fighter(Canvas& c, int port, const float window[4]);
  FighterFiles files_;
  TourKit kit_;
  Canvas::Mark mark_;
  Texture light_;
  Actor actor_[4][2];
  Port port_[4];
  bool tried_ = false, there_ = false;
  double last_ = -1;
  int64_t tick_ = 0;
  uint32_t dice_ = 7;
};

}  // namespace launcher
