// A stage drawn by the launcher (the replay preview): the stage file's model groups ("map_head",
// the decomp's UnkStageDat: map gobj descriptors of a joint tree, its animations, lights and fog),
// the ones each legal stage creates when a match starts (gr<stage>.c's init), their animations
// played on, the stage's lights, and its marked points (the camera's limits, the blast zones).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <functional>
#include <vector>

#include "col_anim.h"
#include "fighter_model.h"
#include "hsd_model.h"
#include "menu_art.h"
#include "stadium_screen.h"

namespace launcher {

// What the match camera needs of a stage: its framing limits and centre (from the marked points),
// its blast zones, and the camera settings of the stage file's grGroundParam.
struct StageCamera {
  float centre[2] = {0, 0};                          // 0x94 (the limits below are relative to it)
  float left = -170, right = 170, top = 120, bottom = -60;
  float blast_left = -250, blast_right = 250, blast_top = 200, blast_bottom = -100;
  float fov = 30;              // its field of view (the "vertical tilt" setting)
  float pan = -10;             // degrees the view tilts down
  float turn_x = 0, turn_y = 0;    // how much it turns toward what it frames, per unit off centre
  float min_distance = 83, max_distance = 1000;
  float smooth = 1, track_ratio = 1, fixed_zoom = 1;
  // The magnifying glass's background (grGroundParam +0xB8..+0xD8, Ground_801C0604 and its
  // neighbours): a colour for each of nine places about the camera's limits, row by row from the
  // top left (above-left, above, above-right, left, inside, right, below-left, below, below-right).
  uint8_t magnify[9][4] = {};
};

// Battlefield's changes of background (grBattle_BG_Callback2): its controller (map group 3) waits
// HSD_Randi(1200) + 2400 frames, shows itself and plays its animation (400 frames), then makes
// another of the backgrounds (map groups 1, 2, 4: HSD_Randi(3) until it is not the one showing)
// beside the old one, the new one coming out of black as the old one goes into it (their colour
// overlays, yakumono_param's two scripts, 200 frames), and takes the old one away. The game's
// random numbers come back from the replay: the first wait is drawn from the game start's seed
// (after one other draw when items are on), the pick and the next wait are the first draws of the
// frames they happen on. Checked against three state logs (seven changes): frames and picks.
struct BgChange {
  int32_t start = 0;    // the frame the controller starts (it shows from the next)
  int32_t pick = 0;     // the frame the new background is made
  int32_t remove = 0;   // the frame the old one is gone (and the controller hidden again)
  int prev = 1, next = 1;   // map groups
};
std::vector<BgChange> battlefield_changes(const replay::Frames& frames, int32_t last);   // (as far as `last`)

class StageModel {
public:
  // `stage`: the Slippi stage id, any versus stage's (stage_table.h). Its file, lights and fog are found
  // through main.dol's tables, as the game finds them. A stage the table does not have is drawn from its
  // file alone (every group its lights and fog name, and the first). False when nothing could be loaded.
  // `match`: the replay, when all of it is there: only the grounds it uses are loaded (Pokemon Stadium's
  // others are files of their own, GrPs1.dat to GrPs4.dat); without it, all of them.
  bool load(Canvas& canvas, const FighterFiles& files, int stage, const replay::Frames* match = nullptr);
  bool loaded() const { return !parts_.empty(); }
  // Its file (GrPs.usd...), null before a load; and its Slippi stage id.
  const char* file() const { return file_.empty() ? nullptr : file_.c_str(); }
  // The file and where it is in the console's memory (EffectWorld::load_stage shares both).
  const Archive& archive() const { return archive_; }
  uint32_t base() const { return base_; }
  int id() const { return id_; }
  // The model groups it creates whose first animation runs over and over where the group stands (the
  // ones whose particle keys EffectWorld::load_stage plays).
  const std::vector<int>& groups() const { return groups_; }
  // One of the stage's animations with particle keys, started by its code as the match goes (Dream Land's
  // tree, Final Destination's sky): on the group from `joint` down (`alone`: on it only), from the frame
  // `from` until `until`, once unless `loop`.
  // Or (`effect`, a generator's number) an effect the stage's own code starts, with no key for it in any animation (the
  // grLib_801C96F8, 9808 and 97DC calls of gr/gr*.c): over and over from `from`, ended at `until`.
  struct EmitterRun {
    int group = 0; uint32_t anim = 0; int joint = 0; bool alone = false, loop = false; int32_t from = 0, until = 0;
    enum How { AtPlace,      // at `place`, sized with the stage (grLib_801C96F8)
               AtJoint,      // the same, where the joint is as it starts
               OnJoint,      // hung on the joint (grLib_801C9808)
               Puffs,        // Yoshi's Story's cloud: one every 12 to 31 frames where the joint is (grStory_801E366C)
               Around };     // Pokemon Stadium's dust as a ground changes: five a frame along the field's edge (grStadium_801D435C)
    int effect = 0;
    How how = AtPlace;
    float place[3] = {0, 0, 0};
    bool ends = false;       // `until` ends what its keys have started too (grLib_801C9854)
    bool clear = false;      // its particles go as it ends (generator type 0x80), or it stops making more
    // One of Pokemon Stadium's other grounds: the file it is from and its group's model there.
    const Archive* archive = nullptr;
    uint32_t model = 0;
    // A group the stage's code moves (those grounds, Fountain of Dreams' columns): its model, animated, put where it
    // is at a match frame. `id` tells two of the same group apart.
    std::function<void(HsdModel&, int32_t)> put;
    int id = 0;
  };
  std::vector<EmitterRun> emitter_runs() const;
  // When the stage shakes the camera (Camera_RequestQuake's loop kind, asked for every frame): first and
  // last frames. Its offset is quake(0, ...), over and over.
  // Whether the match camera also frames a place of the stage's at match frame `frame`: Pokemon Stadium's screen
  // while it tells of a coming change (gr/grpstadium.c's display.xF4).
  bool camera_subject(int32_t frame, float& x, float& y, float box[4]) const;
  const std::vector<std::pair<int32_t, int32_t>>& loop_quakes() const { return loop_quakes_; }
  // Animations at match frame `frame` (60 a second, from the first frame of the replay).
  void update(float frame);
  // Brinstar's acid held at this height, as an event of Training CE's holds it (its surface: 55 under its joint).
  void set_acid(float y) { acid_ = y; acid_set_ = true; }
  // The match it is the stage of (Pokemon Stadium's screen shows it): the replay's frames (their
  // first is update's frame 0), the rest as StadiumScreen::set_match.
  void set_match(const replay::Frames* frames, int timer_seconds, const int characters[4], StadiumScreen::ScreenPos pos);
  // A match still being played: what set_match took from its frames, again for those up to `last` (all final).
  // True when emitter_runs or bg_changes are others than before.
  bool follow_live(int32_t last);
  // Pokemon Stadium's screen, when this is that stage (null otherwise): the preview copies the
  // match picture for it after drawing the match.
  StadiumScreen* screen() { return screen_.loaded() ? &screen_ : nullptr; }
  // In the match camera's order (fn_800301D0): its backgrounds and its solid parts, then (the fighters
  // and items drawn between) the rest of its see-through ones, and after the effects what is in front.
  enum class When { All, BeforeFighters, AfterFighters, Front };
  void draw(Canvas& canvas, const View3D& view, When when = When::All) const;
  // Its model groups one by one, for the Cosmetics menu: how many are loaded, each one's map group (-1: Fountain of
  // Dreams' stars), its camera layer (2 the background, 1, 0, 3 the front) and its model. Only the stage's own file's
  // (`own`: not one of Pokemon Stadium's other grounds).
  struct Layer { int group = 0, layer = 0; bool own = true, stars = false; HsdModel* model = nullptr; };
  size_t layer_count() const { return parts_.size(); }
  Layer layer(size_t i) const { const Part& p = parts_[i]; return {p.group, p.layer, !p.archive || p.archive == &archive_, p.stars, p.model.get()}; }
  // The stage's lights (Ground_801C466C: the light set of the model group its gr*.c marks, the one
  // the stage's own models are drawn under) and the fighters' (ftCo_8009F4A4: the file's "map_plit",
  // under which the fighters and the items are drawn), both as Ground_801C20E0 leaves them (the
  // overrides of map_head +0x18) and at update's frame (their colour animations).
  const std::vector<Light3D>& lights() const { return lights_; }
  const std::vector<Light3D>& fighter_lights() const { return fighter_lights_.empty() ? lights_ : fighter_lights_; }
  // Where the fighters' shadows are cast from (lbShadow_8000F38C: the fighters' light flagged 0x400,
  // else the last that is not ambient): its position, scaled. False when there is none.
  bool shadow_light(float pos[3]) const;
  // A shadow's grey (grGroundParam +4: Ground_801C0508, the HSD_Shadow's intensity).
  int shadow_grey() const { return shadow_grey_; }
  // A marked point of the stage (Ground_801C2D24): 0x94 the camera's centre, 0x95 and 0x96 the
  // camera's limits, 0x97 and 0x98 the blast zones. False when the stage has no such point.
  bool point(int id, float out[3]) const;
  // The stage's own camera (its first model group's perspective camera): field of view in degrees.
  float fov() const { return fov_; }
  const StageCamera& camera() const { return camera_; }
  // The stage's size (grGroundParam +0): its models, points and light positions are scaled by it.
  float scale() const { return scale_; }
  // The stage's fog (the group its callbacks mark for fog, scaled by grGroundParam's first value, as
  // Ground_801C1E94 does), drawn over the stage and the fighters; null when it has none. Its colour
  // is also the colour behind the stage.
  const Fog3D* fog() const { return fog_type_ ? &fog_ : nullptr; }
  // A light's color set apart from the file's (the same): `desc` its HSD_LightDesc in the archive.
  void set_light_color(uint32_t desc, const uint8_t rgba[4]) {
    for (std::vector<SetLight>* set : {&light_set_, &fighter_light_set_}) for (SetLight& l : *set) if (l.at == desc && desc) std::memcpy(l.light.color, rgba, 4);
  }
  // The fog's color set apart from the file's (the Cosmetics editor: a skin's).
  void set_fog_color(const uint8_t rgb[3]) { for (int k = 0; k < 3; ++k) fog_.color[k] = fog_start_[k] = rgb[k]; }
  // Where a joint of one of its groups is at update's frame (for checks); false when it has none.
  bool joint_place(int group, int joint, float out[3]) const;
  // A camera shake of the stage's (quake_model_set, grLib_801C9CEC): its animation `kind` (1 small,
  // 2 medium, 3 large) at `frame`, the offset Camera_SetQuakeOffset takes; false once it is over.
  bool quake(int kind, float frame, float out[2], bool loop = false) const;   // `loop`: over and over
  // The ledges a fighter can catch (coll_data: the outer ends of the floor lines flagged 0x200 that
  // no floor goes on from), scaled like the stage: x, y each.
  const std::vector<std::array<float, 2>>& ledges() const { return ledges_; }
  // The floor lines as the stage file has them (a stage that moves its floors has them where the
  // file does): a fighter on a slope leans with it.
  const std::vector<StageFloor>& floors() const { return floors_; }
  // Dream Land's: where its tree's wind blows, to the left and to the right (left, top, right, bottom); zeros elsewhere.
  std::array<std::array<float, 4>, 2> tree_winds() const;
  // Battlefield's changes of background in this match (set_match works them out); empty elsewhere.
  const std::vector<BgChange>& bg_changes() const { return bg_changes_; }
  // Fountain of Dreams' reflection in its pool (grIzumi_801CCD98, 801CCEA0, 801CD220): false on
  // other stages. draw_reflection draws its picture before the stage is drawn: the main camera
  // (`eye`, `interest`, `main`'s projection) mirrored in y = 0, on an 80x60 viewport at (rx, ry)
  // on the picture, erased to white; the stage's model group that only the mirror sees (group 2,
  // grIzumi_801CCA64: GX link 2), then `draw_others` with the same view (the fighters at low detail
  // and the effects); then the picture copied (RGB565) and given to the pool with the mirror's
  // texture matrix (MTXLightPerspective(fov, aspect, 0.49, -0.49, 0.5, 0.5) times its view).
  bool has_reflection() const { return reflection_part_ >= 0 && pool_found_; }
  static constexpr int kReflectionW = 80, kReflectionH = 60;
  void draw_reflection(Canvas& canvas, const View3D& main, const float eye[3], const float interest[3], int rx, int ry,
                       const std::function<void(const View3D&)>& draw_others);

private:
  void read_ledges();
  // Where the stage is on the disc (main.dol): its file's name, its callbacks (one every 0x14 bytes, flags at +0x10).
  struct Source { std::string file; uint32_t callbacks = 0; };
  static Source find_source(const FighterFiles& files, int stage);
  void place_groups();   // the groups the stage's code moves (kGroupMoves), at the frame just posed
  struct Part {
    std::unique_ptr<HsdModel> model;
    uint32_t anim = 0, matanim = 0;   // first AnimJoint / MatAnimJoint, 0 when none
    bool loop = true, hold = false;   // over and over, else held at its end; `hold`: kept at its first frame
    bool no_fog = false, moves = false;
    struct Start { uint32_t anim = 0, matanim = 0; int joint = 0; bool alone = false, hold = false, loop = false; };
    std::vector<Start> starts;        // the ones on single joints (stage_table.h kStageAnims)
    // A group whose animations change as the match goes (`timed`): each one's start, in order (the last
    // started on a joint is the one it plays), and when the group is there (empty: always).
    struct Clip {
      int32_t from = 0;
      uint32_t anim = 0, matanim = 0;
      int joint = 0;
      bool alone = false;             // on that joint only, not what is under it
      int runs = 0;                   // 0 as its own AObjs say, 1 over and over, 2 once
      float still = -1;               // kept at this frame of it
    };
    std::vector<Clip> clips;
    std::vector<std::pair<int32_t, int32_t>> there;   // from a frame, until (not on) another
    std::vector<std::pair<int32_t, uint32_t>> overlays;   // colour scripts started on it (grMaterial_801C9604)
    bool timed = false, late = false;   // late: its animation shows its first frame a frame later (grAnime_801C7FF8)
    const Archive* archive = nullptr;   // the file it is from, and its descriptor there (map_head's)
    uint32_t desc = 0;
    int ground = 0;                     // Pokemon Stadium: the ground it is of
    int rider = -1;                   // Poke Floats: the joint of group 4 it is on
    bool placed = false;              // `root` in place of the stage's scaling joint
    Mtx34 root;
    int group = -1;                   // its map group
    int layer = 0;                    // the camera's: 2, then 1, then 0, and 3 in front of everything
    bool shown = true;                // made, and not taken away (update's frame)
    bool mirror_only = false;         // drawn by Fountain of Dreams' reflection camera only
    bool stars = false;               // Fountain of Dreams' stars: points, drawn first at point size 18
  };
  // Fountain of Dreams' side platforms (grIzumi_801CCBDC, grIzumi_801CC358): group 3's joints 1
  // (left) and 2 (right) raised to their heights, and group 4 drawn under each as its column,
  // stretched to the height. Index 0 the left (the game's side 0), 1 the right.
  struct FodSide {
    std::vector<std::pair<int32_t, float>> heights;   // the replay's (frame, height), in order
    float start = 0;                                  // yakumono_param +0 / +8
    float base[3] = {0, 0, 0};                        // the column's place: group 3's joint 4 / 6
    bool hidden = false;                              // sunk (update's frame)
    float height = 0, before = 0;                     // update's frame, and the one before
    float at = 0;                                     // the column's animation frame
  };
  // The timeline of the stages whose code moves on with the match, from the replay's events or, for Final
  // Destination, its own clock (grLast_8021B5C4).
  void plan();
  void plan_effects();
  void plan_final_destination();
  void plan_dream_land();
  void plan_stadium();
  void overlay_at(Part& p, uint32_t script, int32_t since) const;
  Mtx34 ground_place(Part& p) const;
  Mtx34 ground_root(int ground, int group, int32_t now, int32_t* windmill = nullptr) const;
  std::vector<EmitterRun> code_runs_;          // the effects the stage's code starts as the match goes (plan)
  int32_t now_ = 0;                            // update's match frame
  void pose_clips(Part& p, int32_t now, float part) const;
  uint32_t nth_anim(const Part& p, uint32_t list_at, int n, int joint = 0) const;   // list_at 4: joints' animations, 8: materials'
  float anim_end(const Part& p, int n, int joint) const;   // how long animation n runs on that joint
  Part* part_of(int group, int ground = 0);
  const replay::Frames* match_ = nullptr;
  size_t planned_ = (size_t)-1;                // the events the timeline was made from
  std::vector<std::pair<int32_t, int32_t>> loop_quakes_;
  struct FogFade { int32_t from = 0; int frames = 1; uint8_t color[3] = {0, 0, 0}; };
  std::vector<std::pair<int32_t, int32_t>> fog_off_;   // no fog on what is drawn from one frame to the other (Ground_801C1E00); its colour stays the sky's
  int fog_type_ = 0;                           // the disc's
  std::vector<FogFade> fog_fades_;             // the fog's colour (and the sky's) goes to this one
  uint8_t fog_start_[3] = {0, 0, 0};
  std::vector<std::unique_ptr<Archive>> ground_files_;
  FodSide fod_[2];
  int column_part_ = -1;              // group 4: drawn once for each side
  float column_height_ = 45.0f;       // grIzumi_801CCBDC's xD8: the column's height at scale 1
  void fod_platforms_at(int32_t now, float frame);
  void fod_heights_from_fighters(const replay::Frames& frames);
  void add_shadow_rule(HsdModel& model, int stage, int group) const;
  void draw_layer(Canvas& canvas, const View3D& view, int layer, int passes) const;
  void pose_column(int side) const;
  void put_column(HsdModel& m, int side, float height) const;
  void column_runs(std::vector<EmitterRun>& out) const;
  int reflection_part_ = -1;          // Fountain of Dreams: the part only the mirror sees
  bool pool_found_ = false;           // the pool's texture that shows the reflection
  Texture reflection_image_;
  std::vector<BgChange> bg_changes_;
  uint32_t bg_scripts_[2] = {0, 0};   // yakumono_param: the new background's overlay, the old one's
  Archive archive_;
  std::string file_;
  uint32_t base_ = 0;
  int id_ = -1;
  std::vector<Part> parts_;
  // A light as loaded, and its colour animation (HSD_LightAnim's AObj: LITC_R/G/B/A tracks).
  struct SetLight {
    Light3D light;
    uint32_t aobj = 0;
    uint32_t pos_aobj = 0, interest_aobj = 0;   // its place's and its interest's animations (HSD_WObjAnim)
    bool loop = false;
    uint32_t at = 0;                            // its HSD_LightDesc in the archive
  };
  void load_light_set(uint32_t lists, bool loop_by_shadow_table, bool all_loop, std::vector<SetLight>& out) const;
  static void light_set_at(const Archive& a, const std::vector<SetLight>& set, float frame, std::vector<Light3D>& out);
  std::vector<SetLight> light_set_, fighter_light_set_;
  std::vector<Light3D> lights_, fighter_lights_;
  int shadow_grey_ = 128;
  std::map<int, std::array<float, 3>> points_;
  float fov_ = 30.0f;
  StageCamera camera_;
  Fog3D fog_;
  float scale_ = 1.0f;
  std::vector<std::array<float, 2>> ledges_;
  std::vector<StageFloor> floors_;
  std::vector<int> groups_;
  float acid_ = 0;
  bool acid_set_ = false;
  StadiumScreen screen_;
  int screen_part_ = -1;          // the display group's index in parts_
  int32_t first_frame_ = 0;
  int32_t fod_taken_ = 0;   // follow_live: the frame the platforms' heights are taken up to
};

}  // namespace launcher
