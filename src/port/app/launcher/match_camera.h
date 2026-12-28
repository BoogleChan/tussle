// The match camera, for the replay preview: frames the fighters as the game's standard camera does
// (its subjects' boxes eased toward their targets, the box around them all, the view that fits it
// turned toward it and kept inside the stage's limits, then eased toward that view), one step a frame.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <vector>

#include "stage_model.h"

namespace launcher {

class MatchCamera {
public:
  static constexpr float kAspect = 1.2173333f;   // the game's projection (640 by 480 at 73:60)

  // A camera subject's state (CmSubjectState): framed always, never, or only while near the
  // middle of the stage's limits (an "auto" subject; once it leaves, not again for 600 frames).
  enum State { kActive = 0, kInactive = 1, kAuto = 2 };
  struct Subject {
    bool active = false;
    int state = kActive;
    int timer = 0;
    bool was_framed = false;
    float pos[2] = {};
    float ext[5] = {-1, 1, 1, -1, 1};      // left, right, up, down, depth (relative to pos)
    float target[5] = {-1, 1, 1, -1, 1};
  };
  struct View {
    float eye[3], interest[3], fov;
    float dist = 0;   // CameraBounds::z_pos after Camera_80029BC4: the shakes are sized by it
  };

  // A new match on `stage`: the camera where the game puts it before its first step.
  void reset(const StageCamera& stage);
  // A fighter's camera subject this frame (ftcamera.c, and each action's camera callback):
  // `box` its camera box (FighterModel::camera_box), `scale` the fighter's own scale (Fighter
  // x34_scale.y: 1, but for a mushroom; not its model size), `facing` +1 right / -1 left.
  // `mode` by its action:
  //   kTrack   most actions (ftCamera_UpdateCameraBox): at (x, y), its reach ahead by its facing;
  //   kFrozen  the blast-zone KOs and Sleep (no camera callback): it stays where it last was, and
  //            the camera keeps framing that place;
  //   kTop     the star KOs and falls onto the screen (ftCamera_80076320): it rides the top of the
  //            blast zone, drawn in;
  //   kRebirth on the respawn platform (ftCo_Rebirth_Cam): framed where the platform stops, (x, y)
  //            being that place;
  //   kOut     out of the match (Sleep, ftCo_800BFD04): not framed any more.
  // `reset` when the subject is (re)made (ftCamera_80076064: the fighter's spawn, and each
  // respawn): its box is taken at once and its vertical reach set, as nothing else sets it.
  enum Mode { kTrack = 0, kFrozen = 1, kTop = 2, kRebirth = 3, kOut = 4 };
  void track(int subject, float x, float y, float facing, const float box[6], float scale, int mode, bool reset);
  // The items that pull the camera this frame (some projectiles: an item's camera kind), by spawn
  // id: items_begin, item for each, items_end (an item not given since items_begin is gone).
  void items_begin();
  void item(uint32_t spawn, int state, float x, float y);
  void items_end();
  // A place of the stage's own it frames (Pokemon Stadium's screen while it tells of a change): `box` its left,
  // right, top and bottom from there.
  void stage_subject(bool framed, float x, float y, const float box[4]);
  // Whether a fighter in an up throw (ThrowHi, ThrownHi) has no camera of its own: Kirby's (ftCo_ThrowHi_Cam).
  static bool kirby_up_throw(const replay::Frames& frames, int port, int follower, int32_t frame);
  // Where the respawn platform a fighter in Rebirth stands on at `frame` stops (kRebirth's place), by the frames so far.
  void rebirth_place(const replay::Frames& frames, int port, int follower, int32_t frame, float& x, float& y) const;
  // The camera state of an item kind (Slippi's item type): kActive or kAuto for the items whose
  // attributes give them a camera box, kInactive (none) for the rest.
  static int item_camera_state(int kind);
  // One frame of the standard camera; `snap` jumps straight to where it is heading (the match's
  // first frame).
  void step(bool snap = false);
  View view() const;
  View target() const { View v; for (int k = 0; k < 3; ++k) { v.eye[k] = t_.target_pos[k]; v.interest[k] = t_.target_interest[k]; } v.fov = t_.target_fov; return v; }

  // Its box's top: where one coming back starts from.
  float top() const { return stage_.top + stage_.centre[1]; }

private:
  struct Transform {
    float pos[3], interest[3], fov;
    float target_pos[3], target_interest[3], target_fov;
  };
  struct Bounds {
    float x_min, x_max, y_min, y_max;
    int count;
  };
  Bounds bounds();
  bool framed(Subject& s) const;
  template <typename F> void each(F f) {
    for (Subject& s : subjects_) f(s);
    for (auto& it : items_) f(it.second.subject);
    f(stage_subject_);
  }
  void aim(const Bounds& b);
  void keep_inside();

  float left() const { return stage_.left + stage_.centre[0]; }
  float right() const { return stage_.right + stage_.centre[0]; }
  float bottom() const { return stage_.bottom + stage_.centre[1]; }

  StageCamera stage_;
  Transform t_{};
  float dist_ = 0;
  std::vector<Subject> subjects_;
  struct Item { Subject subject; bool touched = false; };
  std::map<uint32_t, Item> items_;
  Subject stage_subject_;
  float item_box_[4] = {-15, 15, 20, 0};   // ItCo's item camera box (itPublicData +0x14C..+0x158)
};

}  // namespace launcher
