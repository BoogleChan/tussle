// A fighter drawn by the launcher: its model in a costume (Pl<xx><costume>.dat), the parts the game
// shows at full detail (ftData's part tables), and its animations: the game's action states (the ones
// Slippi records) through main.dol's motion state tables to the animations in Pl<xx>AJ.dat, or the
// results screen's idle (Pl<xx>DViWaitAJ.dat).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fighter_dynamics.h"
#include "hsd_anim.h"
#include "hsd_model.h"

namespace launcher {

struct FighterFiles {
  std::function<bool(const char* name, std::vector<uint8_t>& out)> disc_file;
  std::function<bool(uint32_t address, void* dst, uint32_t size)> dol_read;
};

// The classic mode versus screen (the decomp's gm_1832.c, "IntroEasy"): the camera it draws the
// fighters with (IrRdMap's), the lights (IrAls's), where each side stands (joints 4 and 5 of IrAls's
// model, after its slide in) and how each character is placed and sized there (GmIntEz.dat's
// gmIntroEasyTable: per character an offset and a scale, per slot of a one-on-one more of each).
class VersusScene {
public:
  bool load(const FighterFiles& files);
  bool loaded() const { return loaded_; }
  // The camera: eye, interest, vertical field of view (degrees), aspect, near and far.
  float eye[3] = {0, 0, 62}, interest[3] = {0, 0, 0}, fov = 20, aspect = 1.216667f, near_z = 1, far_z = 5000;
  std::vector<Light3D> lights;
  // Where a fighter of `character` (external id) stands on `side` (0 left, 1 right) and its scale.
  // `own_scale`: the fighter's own model scale, used only when the table could not be read.
  void place(int side, int character, float pos[3], float scale[3], float own_scale = 1.0f) const;
  // The point the side's panel centres on: its anchor and the slot's offsets (no character's own).
  void side_point(int side, float out[3]) const;
  bool has_table() const { return table_; }

private:
  bool loaded_ = false, table_ = false;
  float anchor_[2][3] = {{-9.0f, -10.1f, -4.0f}, {9.0f, -9.4f, -4.0f}};
  float slot_x_ = 0, slot_y_ = 0, slot_scale_ = 1;
  struct Char { float x = 0, y = 0, scale[3] = {1, 1, 1}; };
  Char chars_[28];
};

class FighterModel {
public:
  // `character`: the external id (character select order, as Slippi records it); `costume` its index.
  bool load(Canvas& canvas, const FighterFiles& files, int character, int costume);
  bool loaded() const { return model_.loaded(); }
  HsdModel& model() { return model_; }

  // The classic mode versus screen's pose for its left (0) or right (1) side, played once and held
  // (false when the disc has none for it).
  bool pose_intro(float frame, int side);
  bool has_intro() const { return intro_[0].loaded() || intro_[1].loaded(); }
  // The results screen's idle animation at `frame` (it loops).
  bool pose_results(float frame);
  // The results screen's victory poses (`which` 1 to 3) and its Selected (4) at `frame`, the last one held; read from
  // GmRstM<its letters> the first time. False without one. win_frames: how long it is, 0 none.
  bool pose_win(int which, float frame);
  float win_frames(int which);
  // Action state `state` (Slippi's post-frame action state) at its animation frame.
  bool pose_action(int state, float frame);
  // The same with `owner`'s animation for the state (a thrown fighter plays its thrower's: the
  // thrower's motion table and AJ file, Fighter_ChangeMotionState's arg3).
  bool pose_action_from(FighterModel& owner, int state, float frame);
  // Motion `anim_id`'s animation at `frame` blended over the pose as it is, weighted `w`, from TransN
  // on (ftAnim_8006EDD0 then ftAnim_8006FE9C: the part 0x35 copied whole).
  void blend_motion(int anim_id, float frame, float w);
  // Only animation `anim_id` at `frame` (looped), as the animation skeleton holds it.
  bool pose_anim(int anim_id, float frame);
  // Animation `anim_id` at `frame` (looped) blended in by `w` as ftAnim_8006FE9C does it: from
  // TransN on, TransN and part 0x35 taken whole, the joints swinging in `motion` left alone.
  void mix_anim(int anim_id, float frame, float w, int motion);
  // The mix leaves each joint's rotation on the joint as a quaternion (lb_8000C490), and the frame
  // after, the motion playing on those joints writes only the angles it has tracks for
  // (ftAnim_8006E9B4 without blend frames: the quaternion flag cleared, HSD_JObjAnimAll): an angle
  // without a track is read from what the quaternion left there. lean_stale puts those on the
  // pose of motion `anim_id` when the mix was made at `frame` - 1; lean_keep carries them over a
  // frame the animation does not play (hitlag).
  void lean_stale(int anim_id, int32_t frame);
  // (A frame can be posed more than once: what the frame before left is kept beside this frame's.)
  void lean_keep(int32_t frame) { if (lean_frame_ == frame - 1) lean_frame_ = frame; }
  void lean_made(int32_t frame) { lean_shift(frame); lean_frame_ = frame; }
  struct LeanState { std::vector<std::array<float, 4>> raw, before; int32_t frame, before_frame; };
  LeanState lean_state() const { return {lean_raw_, lean_before_, lean_frame_, lean_before_frame_}; }
  void set_lean_state(LeanState s) { lean_raw_ = std::move(s.raw); lean_before_ = std::move(s.before); lean_frame_ = s.frame; lean_before_frame_ = s.before_frame; }
  // A fighter attribute (ftData +0's block, Fighter +0x110 on): `fallback` when unreadable.
  float attribute(uint32_t offset, float fallback) const;
  // lb_8000C490: `a` weighted `t`, `b` weighted `1 - t` (rotations slerped).
  static void blend(const HsdModel::Srt& a, const HsdModel::Srt& b, float t, HsdModel::Srt& out);
  // Where it stands: position (game units), facing (+1 right, -1 left), and its own size.
  void place(float x, float y, float facing);
  // How far from the stage's plane it stands (a star KO flies into the background): kept until set again.
  void set_depth(float z) { depth_ = z; }
  // Turned by `yaw` radians instead (0 faces the camera of a front view): the stats page's portraits.
  void place_turned(float x, float y, float yaw);
  // The joints as the model has them (no animation), standing where it stood.
  void pose_model();
  // The model as it is posed, its top joint put at `pos` and turned `yaw` about Y instead (until it
  // is posed again): a fighter fallen onto the screen, which the game places as it draws.
  void place_free(const float pos[3], float yaw);
  // A turn added to the way the model faces (radians about the top joint's Y), kept until set again:
  // the turn-around of an aerial jump (ft_800CB6EC).
  void set_turn(float radians) { turn_ = radians; }
  // The top joint's height and depth scaled over the model's (a squash: Yoshi's egg landing).
  void set_squash(float y, float z) { squash_y_ = y; squash_z_ = z; }
  // Floats of the game's own data (main.dol), false when unreadable.
  bool dol_floats(uint32_t address, float* out, int count) const;
  // The lean with a sloped floor (the top joint's turn about X, ft_80089B08), kept until set again.
  void set_lean(float radians) { lean_ = radians; }
  // The legs bent so the feet stand on sloped ground (ft_80089B08), as the model is next placed and
  // until set again: bit 1 one leg, bit 0 the other; `floor` the line of `floors` it stands on.
  void set_feet(uint32_t legs, const std::vector<StageFloor>* floors = nullptr, int floor = -1) { feet_ = floors && floor >= 0 ? legs & 3u : 0; floors_ = floors; floor_ = floor; }
  // The fighter's own attributes (ftData +4, Fighter dat_attrs): a value at `offset`.
  int own_int(uint32_t offset, int fallback) const;
  float own_value(uint32_t offset, float fallback) const;
  // As the versus screen stands it: at `pos`, facing the camera (its motion turns it), scaled;
  // `yaw` turns it further (radians, about the vertical).
  void place_scene(const float pos[3], const float scale[3], float yaw = 0.0f);
  // Mirrored left to right where it stands (the versus screen's placement only).
  void set_flip(bool on) { flip_ = on; }
  // What it holds on the versus screen (Fox's blaster, Ness's bat, Dr. Mario's pill on the right),
  // in its right hand; set up by load for side 0 and 1.
  // Where its head is (HeadN's joint, world space, as last placed); false when unknown.
  bool head(float out[3]) const;
  bool has_article(int side) const { return article_.loaded() && article_sides_ & (1 << side); }
  void draw(Canvas& canvas, const View3D& view, int side = -1);
  // Drawn with an outline (Mr. Game & Watch). The match draws such fighters whole, in every pass, before the others
  // (Camera_80031060), and their items after them: EffectWorld::draw_outlined_items.
  bool outlined() const { return !outline_variants_.empty(); }
  const uint8_t* flat_rgba() const { return flat_rgba_; }
  const uint8_t* outline_rgba() const { return outline_rgba_; }
  float scale() const { return scale_; }
  // The top joint's height scale set apart from its size (EntryStart's rise from the platform,
  // ftCo_EntryStart_Phys); negative: its size, as normal. Kept by place() until changed.
  void set_height_scale(float y) { height_ = y; place(x_, y_, facing_); }
  // The match camera's box around it (ftData +0x3C): out[0] its height above the feet, out[1] its
  // reach behind, out[2] ahead, out[3..5] up, down and depth; at its own size (unscaled).
  bool camera_box(float out[6]) const {
    if (!has_camera_box_) return false;
    for (int k = 0; k < 6; ++k) out[k] = camera_box_[k];
    return true;
  }

  // Its fighter data (Pl<xx>.dat, ftData at its first root) and the motion (index into ftData's
  // action table: animation and script) of an action state, -1 when it has none: what the replay
  // preview reads hitboxes and hurtboxes from.
  const Archive& data() const { return data_; }
  // The costume's file, its headgear's model (unloaded when it has none), and Mr. Game & Watch's colours, for the
  // Cosmetics menu (cosmetics_ui.cpp).
  const Archive& costume_file() const { return costume_; }
  int costume_index() const { return costume_index_; }
  HsdModel& worn() { return worn_; }
  void set_flat_colours(const uint8_t body[4], const uint8_t outline[4]) {
    std::memcpy(flat_rgba_, body, 4);
    std::memcpy(outline_rgba_, outline, 4);
    model_.set_diffuse(flat_rgba_);
  }
  int motion_of(int state) const { return anim_id_of(state); }
  int kind() const { return kind_; }
  // The model parts (ftData +8: ftParts' lookup; Peach's golf club, racket and pan, Link's sword...):
  // the variant each shows (-1 none), and the ones it shows as an action begins
  // (Fighter_ChangeMotionState: ftParts_80074A8C puts the defaults back).
  void set_parts(const std::vector<int8_t>& shown);
  // The fighter as its shadow's picture sees it (lbShadow_8000F38C between ftDrawCommon_80081200 and
  // _80081168): the low detail model (ftData +0x08's lookup 1) shown in place of full detail, each
  // part in the variant it shows now, drawn as a flat silhouette in `grey`.
  void draw_shadow(Canvas& canvas, const View3D& view, uint8_t grey);
  // At low detail as it is (Fountain of Dreams' reflection: ftDrawCommon_80081140), unshaken.
  void draw_low(Canvas& canvas, const View3D& view);
  float name_tag_height() const;   // how far over its place the P1-P4 tag is (attributes +0xFC, ftLib_80086F80)
  // Where the camera follows it (ftLib_GetCameraBonePos): its attributes' camera bone (+0x16C, a
  // skeleton bone) with their offset (+0x170) through that joint, in the world as posed. The shadow's
  // camera looks at it (lbShadow_8000F38C: the camera subject's bone_pos).
  bool camera_bone_pos(float out[3]) const;
  const std::vector<int8_t>& part_defaults() const { return part_defaults_; }
  // The joint the fighter holds items at (ftData +8 -> +0x10: it_8026AB54's bone), -1 when unknown.
  int item_hold_joint() const;
  // An action's animation length (its motion's frames), 0 when it has none.
  float action_frames(int state) { const FigaTree* t = animation(anim_id_of(state)); return t ? t->frames() : 0.0f; }
  // The joint of a common part (Fighter_Part: PlCo.dat's part table for its kind), 0 when unknown.
  // A joint the blends between motions take whole, never mixed (ftAnim_8006FE9C, ftAnim_8006E7B8):
  // the joints before TransN (the blends start at it), TransN and part 0x35 (ftParts: flags_b4),
  // and Mewtwo's joint 1 (ftMt_Init_OnLoad sets flags_b4 on parts[1]).
  bool copied_joint(int j) const {
    const int trans_n = std::max(1, common_bone(1));
    return j <= trans_n || j == common_bone(0x35) || (kind_ == 16 && j == bone_joint(1));
  }
  int common_bone(int part) const { return part >= 0 && (size_t)part < parts_.size() ? parts_[(size_t)part] : 0; }
  // The joint of this model for a bone as the game numbers it (the fighter file's hurtboxes,
  // hitboxes, effects, hold and shield bones; the common parts table): the game adds bones to
  // some fighters' skeletons (PlCo's list at +0x14, ftParts_800753D4: Link's and Young Link's
  // shield bone, Kirby's hat bones), numbered among the model's own. -1 for an added bone.
  int bone_joint(int bone) const {
    int before = 0;
    for (uint8_t a : added_bones_) { if ((int)a < bone) ++before; else if ((int)a == bone) return -1; }
    return bone - before;
  }
  const std::vector<uint8_t>& added_bones() const { return added_bones_; }
  // Where data() is in the canvas's guest memory (its held article's model uploaded it), 0 if not.
  uint32_t data_base() const { return article_.loaded() ? article_.base() : 0; }
  // A part's own rotation about x set after the animation (ftPartSetRotX: Fox's Fire Fox turns
  // XRotN along its flight), the world matrices worked out again.
  void turn_part_x(int part, float angle);

  // The shield's pose (ftCo_80091E78), over the pose as it is: ftData +0x20's joint tree (the guard
  // pose) tilted toward `tilt_deg` (ftCo_80091BC4's angle, +10) by motion 38's animation as far as
  // `tilt` (0..1) says, blended in by `weight` (GuardOn's progress; 1 once up). Joints that swing on
  // their own in motion `motion` are left to the dynamics.
  void pose_guard(float weight, float tilt, float tilt_deg, int motion);
  // GuardOn's length (Fighter_Create's x2E8: motion 0x25's frames), 0 when unknown.
  float guard_on_frames();
  // How many frames animation `anim_id` has (0 when there is none).
  float motion_frames(int anim_id);
  // The shield's joint (ftData +8 -> +0x11), -1 when unknown.
  int shield_joint() const;
  // The shake a damaged fighter is drawn with (ftCo_80090594, ftCommon_8008021C): PlCo.dat's
  // tables at +0x24 (Fighter_804D6530: 0 in the air, 1 on the ground, 2 electric), entry `index`
  // of table `table` (wrapping round its length). False without the table.
  bool damage_shift(int table, int index, float out[2]) const;
  // Drawn this much to the side in the world (ftDrawCommon_8008051C: the view times a
  // translation), the joints left where they are. Set by the preview for each frame.
  void set_shake(float x, float y) { shake_[0] = x; shake_[1] = y; }
  // The costume's animated textures (eyes, mouths: ftAnim_80070200's list, ftData +0x08's for the
  // costume) and the frame each shows (ftAnim_800704F0, the script's event 40; all 0 as a motion
  // begins, ftAnim_80070654). How many there are; set_texture_frames applies the frames that changed.
  size_t texture_anim_count() const { return costume_tobjs_.size(); }
  void set_texture_frames(const std::vector<float>& frames);
  // A value of ftCommonData (PlCo.dat's first root, read once for every fighter) at `offset`.
  float common_value(uint32_t offset, float fallback) const;
  int common_int(uint32_t offset, int fallback) const;
  // The joints that swing on their own (Marth's cape, Fox's tail...): stepped by the preview.
  FighterDynamics& dynamics() { return dynamics_; }
  // What the costume wears on its head (Jigglypuff's bow, flower, hat and crown): it follows the
  // fighter's joints by itself; these swing its own loose ends with the fighter's dynamics.
  void reset_worn();
  void step_worn(bool ground_check, const std::vector<StageFloor>& floors, const Wind& wind);
  // The frame dynamics_ was last stepped to (the preview's bookkeeping), INT32_MIN when never.
  int32_t dynamics_frame = INT32_MIN;
  // How many frames motion `anim_id` blends in from the pose shown before it (ftData +0x10: two
  // bytes a motion, the first; Fighter x28, what Fighter_ChangeMotionState passes to
  // ftAnim_8006EBE8 when its caller gives 0). 0 for none.
  float motion_blend(int anim_id) const;
  // The motion's animation loops by itself (ftData +0xC: its flags, x594_b1_loop).
  bool motion_loops(int anim_id) const;
  // The joints as last shown after the animation's blend (the displayed skeleton the next frame's
  // blend starts from), and its frame (INT32_MIN none): the preview's bookkeeping.
  std::vector<std::array<float, 4>> lean_raw_;   // a mixed joint's rotation as left on it (x, y, z; [3]: mixed)
  std::vector<std::array<float, 4>> lean_before_;   // the same of the frame before
  int32_t lean_frame_ = INT32_MIN, lean_before_frame_ = INT32_MIN;
  void lean_shift(int32_t frame) { if (lean_frame_ == frame - 1) { lean_before_ = lean_raw_; lean_before_frame_ = lean_frame_; } }
  int32_t shown_frame = INT32_MIN;
  int shown_character = -1;
  std::vector<HsdModel::Srt> shown_pose;
  // The pose a frame's blend step started from (shown at step_from_frame, the frame before), kept
  // so that posing the same frame again (the effects, another fighter's throw) starts from it too.
  std::vector<HsdModel::Srt> step_from;
  int32_t step_from_frame = INT32_MIN;
  // The joints a part pose (or the hand's hold) held at `part_kept_frame`, as they stood: the
  // motion's animation does not move them, so the next motion blends in from there.
  // (and the same of the frame worked out before it: a frame can be posed more than once.)
  std::vector<std::pair<int, HsdModel::Srt>> part_kept, part_before;
  int32_t part_kept_frame = INT32_MIN, part_before_frame = INT32_MIN;
  // The swinging joints as they stood on the frame before a shield went up (at swung_frame): the shield's blend is
  // worked out again from its first frame each frame, and starts from them.
  std::vector<std::pair<int, HsdModel::Srt>> swung;
  int32_t swung_frame = INT32_MIN;
  // The pose blended from `from` toward the animation's pose as it is now, by `t` (ftAnim_8006FE9C:
  // from TransN on, part 0x35 copied, the dynamics' own joints left), into the pose.
  void blend_from(const std::vector<HsdModel::Srt>& from, float t, int motion);
  // A part animation (ftData +0x1C: a hand's poses, Fighter x8B0) over the pose as it is: slot
  // `slot`'s animation `index` at its first frame on the joints from the slot's first on
  // (ftAnim_ApplyPartAnim: slot 1 is the hand that holds items, its animations the ways of
  // holding). The game keeps those joints out of the motion's animation while it is on. False when
  // the fighter has none; the caller works the world matrices out again.
  // The part animations (ftData +0x1C: up to five slots, each a few joints and their poses: the
  // hands, the face, some fighters' ears or eyes). pose_part_anim poses a slot's joints with pose
  // `index`: at once, or (`time` > 0: a timed one, `ticks` frames after it was put on) as far as
  // the game has moved them from where they are by then.
  // Which joints the motion `anim_id` shows at `frame` (its animation's visibility tracks), over
  // the flags the joints have. A joint keeps what an animation last set until another sets it (Mr.
  // Game & Watch's throws show a part and hide it again as they end), so whoever poses the model
  // carries the flags along: reset_visibility puts back the model's own, and the two below hold
  // them between frames (the frame they are for, and the flags).
  void motion_visibility(int anim_id, float frame);
  bool motion_has_visibility(int anim_id);
  void reset_visibility();
  int32_t visibility_frame = INT32_MIN;
  std::vector<uint8_t> visibility;
  // The joint the motion hands over as it ends (its flags' three bits at Fighter x596, a
  // Fighter_Part; -1 none): the motion that follows it takes that joint's turn and place from its
  // own animation at once and does not blend them in (Fighter_ChangeMotionState). A Turn's is YRotN.
  int motion_handover_joint(int anim_id) const;
  bool has_part_anims(int slot) const;
  // The joints part-animation slot `slot` poses (ftData +0x1C: its list at +4, x2 long).
  std::vector<int> part_joints(int slot) const;
  bool pose_part_anim(int slot, int index, float time = 0.0f, int ticks = 0);
  float part_anim_length(int slot, int index) const;   // the pose's own length in frames (lb_8000BFF0)
  // The world matrices worked out again from the pose as it is now.
  void recompute() { place(x_, y_, facing_); }

  static constexpr int kNana = 26;   // Nana as a character of her own (the Ice Climbers are 14)
  static const char* file_code(int character);   // "Fx" for Fox...
  // Costume `costume`'s letters in its file's name ("Re": PlFxRe.dat), null past the last; Mr. Game & Watch's four are
  // colours in his own file, so he has only "Nr".
  static const char* costume_code(int character, int costume);
  static int internal_kind(int character);

private:
  // Shows the low-detail meshes (ftData +0x08 lookup 1) for `draw`, then puts every mesh back.
  void at_low_detail(const std::function<void()>& draw);
  void apply_tree(const FigaTree& t, float frame, bool shared, bool moves_fighter);
  // The motion's animation moves the fighter by TransN (ftData +0xC: its flags, x594_b0).
  bool motion_moves_fighter(int anim_id) const;
  // (Thrown F, B, Hi, Lw, LwWomen; on Donkey Kong's shoulder and thrown from it: ShoulderedWait to ThrownFLw.)
  static bool thrown_state(int state) { return (state >= 0xEF && state <= 0xF3) || carried_state(state); }
  static bool carried_state(int state) { return state >= 266 && state <= 274; }
  const FigaTree* animation(int anim_id);
  int anim_id_of(int state) const;

  FighterFiles files_;
  int character_ = -1, kind_ = -1;
  static std::vector<int8_t> default_parts(int kind, int costume, int count);
  std::vector<std::vector<std::vector<uint8_t>>> part_variants_;   // [part][variant]: its meshes
  std::vector<std::vector<std::vector<uint8_t>>> outline_variants_;   // Mr. Game & Watch's outline (his items' list +0x28)
  uint8_t flat_rgba_[4] = {}, outline_rgba_[4] = {};
  std::vector<std::vector<std::vector<uint8_t>>> low_variants_;    // the same at low detail (lookup 1)
  std::vector<int8_t> part_defaults_, parts_shown_;
  Archive data_;                    // Pl<xx>.dat (ftData)
  std::vector<uint8_t> aj_;         // Pl<xx>AJ.dat
  uint32_t anim_table_ = 0;         // ftData's animation table (0x18 a motion)
  // The top joint's first scale when it is not the model's (Fighter x34_scale.z, Fighter_UpdateModelScale):
  // Mr. Game & Watch is drawn flat (his own attributes' first value, 0.01). 1: the model's scale.
  float depth_scale_ = 1.0f;
  // Nana's motions without an animation of their own play Popo's (ftData_80085FD4: his table's
  // entry, and so his AJ file): PlPp.dat, PlPpAJ.dat and his table. Empty for everyone else.
  Archive lead_data_;
  std::vector<uint8_t> lead_aj_;
  uint32_t lead_table_ = 0;
  bool borrowed(int anim_id) const;   // the motion plays the leader's animation
  HsdModel model_;
  const FigaTree* win(int which);
  FigaTree wins_[4];
  bool wins_tried_ = false;
  FigaTree results_, intro_[2];   // IntroL, IntroR
  std::map<int, std::unique_ptr<FigaTree>> anims_;
  void attach_article();

  float scale_ = 1.0f;
  float depth_ = 0.0f;
  bool has_camera_box_ = false;
  float camera_box_[6] = {};
  float x_ = 0, y_ = 0, facing_ = 1, yaw_ = 0;
  bool turned_ = false, scene_ = false, flip_ = false;
  float turn_ = 0.0f, lean_ = 0.0f;
  uint32_t feet_ = 0;
  const std::vector<StageFloor>* floors_ = nullptr;
  int floor_ = -1;
  void plant_feet();
  float shake_[2] = {0.0f, 0.0f};
  int costume_index_ = 0;
  Archive costume_;                 // Pl<xx><costume>.dat, kept for its texture animations
  uint32_t costume_matanim_ = 0;    // its _matanim_joint
  std::vector<uint16_t> costume_tobjs_;
  std::vector<float> texture_frames_;
  float scene_pos_[3] = {}, scene_scale_[3] = {1, 1, 1}, scene_yaw_ = 0;
  // The held article: its model, the joint the hand holds, the hand's joint, its size.
  void load_worn(Canvas& canvas, const char* costume_suffix, int costume);
  void attach_worn();
  void draw_worn(Canvas& canvas, const View3D& view);
  void draw_outlined(Canvas& canvas, const View3D& view);
  void read_variants(uint32_t lookup, std::vector<std::vector<uint8_t>>& out) const;   // one model's variants (FtPartsVisLookup)
  HsdModel worn_;                        // the costume's headgear
  FighterDynamics worn_dynamics_;
  int worn_joint_ = -1;                  // the fighter's joint it sits on
  std::vector<uint8_t> worn_meshes_[2];  // its meshes at full and at low detail
  HsdModel article_;
  int article_sides_ = 0, article_joint_ = -1, hand_joint_ = -1, head_joint_ = -1;
  std::vector<uint8_t> parts_;   // part -> joint
  std::vector<uint8_t> added_bones_;   // the bones the game adds, as it numbers them
  float squash_y_ = 1.0f, squash_z_ = 1.0f;
  float height_ = -1.0f;         // set_height_scale's
  float article_scale_ = 1;
  FighterDynamics dynamics_;
  std::vector<HsdModel::Srt> guard_tree_;   // ftData +0x20's pose, a joint each
};

}  // namespace launcher
