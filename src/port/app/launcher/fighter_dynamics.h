// A fighter's dynamic bones (the decomp's ft/ftdynamics.c and lb/lb_00F9.c): chains of joints the
// animation lets go of, such as Marth's cape and Fox's tail, that swing from where they were each
// frame: pulled by gravity, kept within an angle of their rest direction, damped, pushed out of the
// fighter's own collision spheres and off the floor. ftData +0x2C holds the chains and their
// settings; each action's animation says which joints of a chain it still drives (its flags +0x10,
// and ftData +0x10's slot into the chains' tables).
//
// It is state carried from frame to frame, so the preview steps it frame by frame (and warms it up
// over the frames before a jump).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <vector>

#include "hsd_model.h"
#include "menu_art.h"

namespace launcher {

// A gust (lb_800119DC, lb_80011A50): what moves, explosions and some stages swing every chain near them with. It is set by
// where and when it starts, so any frame of it can be worked out on its own.
struct Gust {
  int32_t from = 0;         // the frame its age is 0 on (the stage ages it before the fighters' chains are stepped)
  int32_t aged = 0;         // how old it is on the first frame it blows (made before the game ages them that frame: 1)
  int32_t life = 0;         // frames it lasts, below 0 for good
  bool box = false;         // a wind over an area, `at` its direction; else a push away from `at`
  float at[3] = {};
  float strength = 0, fade = 0, pulse = 0;   // the fade a frame, the pulse's angle a frame
  float area[4] = {-100000, 100000, 100000, -100000};   // a wind's: left, top, right, bottom
};
// The gusts there are on one frame.
struct Wind {
  struct Push { bool box; float at[3]; float strength; float area[4]; };
  std::vector<Push> pushes;
  bool blowing = false;   // lb_80011ABC: a stage's wind is, which lets all of Marth's and Roy's capes go
  void at_frame(const std::vector<Gust>& gusts, int32_t frame);
};

class FighterDynamics {
public:
  // Reads ftData's chains (`data`: Pl<xx>.dat, ftData its first root) for a fighter of internal
  // kind `kind`. False when it has none.
  // `added`: the bones the game adds to the skeleton, as it numbers them (FighterModel::bone_joint).
  bool load(const Archive& data, int kind, const HsdModel& model, const std::vector<uint8_t>& added = {});
  // The chains of something worn (Jigglypuff's bow and hat: ftCo_8009DC54), `count` of ftData's from
  // `first` on, numbered among `worn`'s own joints. No animation drives them: they always swing.
  bool load_worn(const Archive& data, const HsdModel& worn, uint32_t first, uint32_t count);
  bool any() const { return !sets_.empty(); }
  // Whether joint `joint` swings on its own in motion `motion` (the animation does not move it).
  bool is_dynamic(int joint, int motion) const;
  // The joints the action's script has switched so far (event 50, ftAction_80072B94 /
  // ftCo_8009E318), in order: each turns its chain's swinging on from it, or off up to it.
  void set_toggles(std::vector<int> joints) { toggles_ = std::move(joints); }
  // Back to the start (ftCo_8009CF84): every chain's joints where `model` has them now (posed and
  // its matrices worked out), at rest.
  void reset(const HsdModel& model);
  // One frame (Fighter_procDynamics), `model` posed for it by its animation: the chains' joints
  // turned in model.pose() and its matrices worked out again by `recompute`. `motion`: the action's
  // motion (ftData's animation table index, -1 none); `ground_check`: the fighter stands on the
  // ground (the chains are kept above `floors`, the lines it stands on).
  template <class Recompute> void step(HsdModel& model, int motion, bool ground_check, const std::vector<StageFloor>& floors, const Wind& wind, Recompute&& recompute) {
    configure(model, motion, wind.blowing);
    put_back(model);
    recompute();
    solve(model, ground_check, floors, wind);
    put_back(model);
    recompute();
    remember(model);
  }
  // A frame the chains are not stepped on (hitlag). The action may have changed on it (a hit), and the joints its
  // animation lets go of or takes back with it: the ones that swing stay where they are.
  template <class Recompute> void hold(HsdModel& model, int motion, const Wind& wind, Recompute&& recompute) {
    configure(model, motion, wind.blowing);
    put_back(model);
    recompute();
    remember(model);
  }
  // The chains' joints as the last step left them, into model.pose() (a frame drawn again).
  void put_back(HsdModel& model) const;
  // The swinging joints as they stand, into a pose the next frame blends from: an animation that takes one back moves it
  // from where it had swung to.
  void leave_in(std::vector<HsdModel::Srt>& pose) const;

private:
  struct Node {
    int joint = -1;
    float rot[3] = {}, t[3] = {}, s[3] = {1, 1, 1};   // the joint's rotation (carried), its rest translation and scale
    float rest[3] = {};          // +0x58: the rest direction's rotation
    float pos[3] = {};           // +0x2C: where the joint was (world)
    float axis[3] = {1, 0, 0};   // +0x38, +0x44: its swing (axis, angle a frame)
    float speed = 0;
    float length = 0;            // +0x48: to the next joint
    float stiffness = 1, converge = 0;      // +0x4C, +0x50
    int twist_axis = 0;          // +0x54: the axis its own twist is damped about (-1 z, 0 x, 1 y)
    float max_bend = 0, damping = 0, max_swing = 0, gravity = 0;   // +0x68, +0x84, +0x88, +0x8C
    bool dynamic = true;         // parts[].x8 flags_b0
    float shown[3] = {};         // where the joint was drawn the frame before (its jobj->mtx)
    bool has_shown = false;
  };
  struct Set {
    std::vector<Node> nodes;
    float pos[3] = {1, 1, 0};    // DynamicsDesc::pos (x scales the stiffness, z the gravity)
    int first = 0;               // the first joint that swings (bone_id; 0x100: none)
  };
  struct Collider { int joint; float offset[3]; float radius; };

  void add_sets(const Archive& data, const HsdModel& model, const std::vector<uint8_t>& added, uint32_t first, uint32_t count);
  void configure(const HsdModel& model, int motion, bool blowing);
  // Each chain joint's place as this frame leaves it, for a joint let go next frame.
  void remember(const HsdModel& model);
  void solve(HsdModel& model, bool ground_check, const std::vector<StageFloor>& floors, const Wind& wind);
  // The first joint of each chain the animation of `motion` drives no more (0x100: it drives all).
  void firsts(int motion, std::vector<int>& out) const;

  const Archive* data_ = nullptr;
  uint32_t ft_ = 0, dyn_ = 0;
  int kind_ = -1;
  bool always_ = false;   // load_worn
  std::vector<Set> sets_;
  std::vector<Collider> colliders_;
  std::vector<int> toggles_;
};

}  // namespace launcher
