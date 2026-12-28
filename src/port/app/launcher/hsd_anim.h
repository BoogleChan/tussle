// Melee's joint animations (the figatrees of the Pl*AJ.dat files): each joint's tracks of keyframes,
// evaluated at any frame the way the game's HSD library steps them (fobj.c's interpreter, run from the
// start of the track to the frame asked for), and written into a model's pose.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <vector>

#include "hsd_model.h"
#include "menu_art.h"

namespace launcher {

class FigaTree {
public:
  // An animation: a whole archive (one entry of an AJ file) whose root is the figatree.
  bool load(std::vector<uint8_t> file);
  bool loaded() const { return !nodes_.empty(); }
  float frames() const { return frames_; }
  // Poses `pose` at `frame`: joint k takes the tracks of the tree's node k. With `keep_root_motion`
  // false, the translation of `root_motion_joint` stays as it is (the game moves the fighter by it).
  void apply(float frame, std::vector<HsdModel::Srt>& pose, int root_motion_joint = -1) const;
  // The same with node k going to joint `joint_of[k]` (a tree of the common parts: the thrown
  // animations, one node a Fighter_Part, played on any fighter's skeleton through its part table).
  // `whole`: when given, only these joints take all their tracks; the others take theirs up to the
  // first translation track (another fighter kind's motion: ftAnim_8006F628, lbAnim_8001E7E8).
  void apply_mapped(float frame, std::vector<HsdModel::Srt>& pose, const std::vector<uint8_t>& joint_of, int root_motion_joint = -1,
                    const std::vector<int>* whole = nullptr) const;
  // The tree's visibility tracks at `frame` (HSD_A_J_NODE 11: the joint; HSD_A_J_BRANCH 12: the
  // joint and everything under it; shown above 0.5, JObjUpdateFunc): sets the joints' hidden flags.
  // Donkey Kong's big head and Mr. Game & Watch's spare parts are shown and hidden this way.
  void apply_visibility(float frame, std::vector<HsdModel::Joint>& joints) const;
  bool has_visibility() const;
  // Whether the tree's node has a track of that type (HSD_A_J_ROTX 1, ROTY 2, ROTZ 3...).
  bool has_track(size_t node, int type) const;
  size_t nodes() const { return nodes_.size(); }

private:
  struct Track { uint16_t length = 0; int16_t start = 0; uint8_t type = 0, frac_value = 0, frac_slope = 0; uint32_t data = 0; };
  Archive archive_;
  float frames_ = 0;
  std::vector<std::vector<Track>> nodes_;   // per joint
};

// A joint animation of a scene or a stage (HSD_AnimJoint: child, next, AObjDesc; tracks as FObjDescs),
// beside the model's joints in tree order, at `frame` (looped over its end frame when `loop`, or
// when its own AObj says so: AOBJ_ANIM_LOOP):
// rotations, translations (and PATH: along a spline), scales, and NODE / BRANCH visibility. Returns the longest end frame.
// `first_joint`: the joint the animation joint goes with (a part of the tree: HSD_JObjReqAnimAll on
// one joint of a model); `siblings` false: that joint and those under it only, not the ones after it; `below` false: not those under it either.
float apply_anim_joint(const Archive& archive, uint32_t anim_joint, float frame, HsdModel& model, bool loop = true,
                       size_t first_joint = 0, bool siblings = true, bool below = true);

// A PATH track's value as a place: that far (0..1) along the spline of the joint the AObj names, through
// that joint's own turn, size and place. `out` is left alone when there is none.
bool path_point(const Archive& archive, uint32_t aobj, float along, float out[3]);

// One keyframe track's value at a frame (exposed for tests).
float evaluate_track(const uint8_t* data, uint32_t length, int16_t start, uint8_t frac_value, uint8_t frac_slope, float frame);

}  // namespace launcher
