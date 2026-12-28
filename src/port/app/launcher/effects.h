// The game's effects in the launcher's replay preview. Melee's effect files (EfCoData.dat for the
// common ones, Ef<xx>Data.dat for each character's: a particle bank and effect models) are loaded the
// way efLib does, and effects are spawned the way the game spawns them:
//   - hits: efSync_Spawn / efAsync_Dispatch with the ids hits use (ftColl.c's hit_effect_ids and
//     ftColl_80078538), where the replay's hits landed (hit_detect.h);
//   - the fighters' own: each action's script run as the action plays (ftAction.c's event 10 and
//     ftCo_8009F834: dust, flashes, sparkles), the specials' code (efSync_Spawn from ftFox's and
//     ftMars's states: the Reflector, Fire Fox, Illusion, Shield Breaker, Counter), and the sword
//     trail (ftafterimage.c, from the script's event 49);
//   - the items a character's specials make that the replay records: the blaster in Fox's and
//     Falco's hand, their lasers, the Illusion's ghosts.
// Effect models are posed by their animations, the particle keys in them starting generators
// (efLib_Cb_DPtcl); effects that follow a fighter's joint follow it (the RObj constraints efLib
// sets), and an action change takes a fighter's effects away as Fighter_ChangeMotionState does.
//
// The preview can show any frame (the timeline, the loop starting over), so the world is rebuilt
// from a little before the frame asked for whenever it cannot just step forward, and the random
// numbers are seeded from the frame number each frame: a frame looks the same however it was
// reached.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <climits>
#include <cstdint>
#include <map>
#include <memory>
#include <unordered_set>
#include <vector>

#include "col_anim.h"
#include "fighter_model.h"
#include "fighter_script.h"
#include "hit_detect.h"
#include "hsd_model.h"
#include "particles.h"
#include "replay_library.h"
#include "match_camera.h"
#include "stage_model.h"

namespace launcher {

// A replay's fighter posed at a frame as the game draws it: its action's animation at the action's
// frame, where it stands, and what the game turns besides the animation (Fox's and Falco's Fire
// Fox: XRotN along the flight; the shield's pose and its tilt from the stick). With `dynamics`, the
// joints that swing on their own (Marth's cape, Fox's tail) too: stepped from the frame they were
// last stepped to, or warmed up over the frames before a jump. False when the replay has no
// fighter there.
bool pose_replay_fighter(FighterModel& model, const replay::Frames& frames, int port, int follower, int32_t frame,
                         bool dynamics = false);

// Whether the fighter shows the item in its hand at `frame` (Fighter x221E_b3; hidden, the hand is free too).
bool shows_held_item(const FighterModel& model, const replay::Frames& frames, int port, int follower, int32_t frame);
// The same for item `it`: false when it is in its holder's hand and hidden there.
bool held_item_shown(const FighterModel& model, const replay::Frames& frames, const replay::ItemFrame& it, int32_t frame);

// How deep each fighter stands on each frame (FighterFrame::z), which the replay does not record:
//   - fighters on the ground that stand in each other are pushed apart in depth, a step a frame
//     (ftCommon_8007E0E4 and ftCommon_8007DD7C: ftCommonData +0x454 a frame up to +0x458, by the
//     boxes of ftData +0x50), and drift back when they no longer do; the push is worked out one
//     frame and moves the fighter the next (Fighter_procPhys);
//   - leaving the ground puts a fighter back at 0 (ftCommon_8007D5D4);
//   - a grabbed fighter is put at its grabber's hand (part 0x34) each frame.
// `fighter` gives the models (their data, and the grabber's pose). Checked against three state
// logs: right on about 70 to 90% of the frames a fighter is off 0, a step or two out on most of the rest
// (the game's test for standing on the same floor, and its hitlag flag, are only approximated).
// `walk`: a match still being played, a stretch at a time: on from where it stopped, to `last`.
struct DepthWalk { float z[4][2] = {}; int32_t next = INT32_MIN; };
void fighter_depths(replay::Frames& frames, const FighterLookup& fighter, DepthWalk* walk = nullptr, int32_t last = 0);
// What the fighters' poses read of their match besides its frames. Each EffectWorld has its own: several matches can be
// posed at once (a room's match in the practice window, an event's example on its television), on several threads.
struct MatchShared {
  FighterLookup models;                                  // the models the fighters are drawn with: a thrown one plays its thrower's animation
  std::map<int, uint8_t> item_attr0;                     // each item kind's first attribute byte (ItemAttr)
  std::unordered_set<const replay::ItemFrame*> in_hand;  // the common items in a hand (index_items_in_hand)
  std::map<uint32_t, int> holder;                        // spawn -> the port holding it, as far as that has come
  std::map<int64_t, int> hit_element;                    // what each hit was made of (HitEvent::element), by hit_key
  std::vector<Gust> gusts;
  std::vector<StageFloor> floors;
};
// The match being posed on this thread: the EffectWorld's used last on it (EffectWorld::use), none's before that.
MatchShared& match_shared();
// The stage's floor lines the fighters lean with (EffectWorld::set_floors).
std::vector<StageFloor>& stage_floors();
// In the air the frame before, struck this frame exactly on a floor: it landed first (effects_fighters.cpp).
bool struck_on_landing(const replay::FighterFrame& was, const replay::FighterFrame& now);
// The match's gusts, which the fighters' capes, hair and tails swing in (EffectWorld::quakes, follow_live).
std::vector<Gust>& match_gusts();

// A star KO (DeadUpStar, ftCo_DeadUpStar_Anim): the fighter flies off into the background over
// x508 frames (after x504), then is gone (its stock lost, the twinkle shown) until it comes back.
// `z` its depth there at `frame` (0 when it is not in one); false when it is gone or not shown.
struct StarKo { int wait = 1, travel = 130, hold = 45; float depth = -350.0f; };
StarKo& star_ko();
bool star_ko_depth(const replay::Frames& frames, int port, int follower, int32_t frame, float* z);
// A fighter falling onto the screen (DeadUpFall and what follows it, actions 6-10): where it is in
// the camera's space at `frame` (x right, y up, z toward the viewer: the camera looks down -z).
// The game puts the top joint there as it draws (ftDrawCommon_80080E18: the camera's inverse view
// matrix times the place), turned to face the screen. False when it is not in such a fall or is gone.
bool screen_ko_place(const replay::Frames& frames, int port, int follower, int32_t frame, float cam[3]);
// The frame a fighter's KO is counted (ftCo_800D34E0: its stock goes, the HUD's damage flies
// apart): the Dead action's first frame for a blast KO, the end of a star KO's flight, the end of a
// fall onto the screen. INT32_MIN when `frame` is not in a KO; `from`: the Dead action's first frame.
int32_t ko_frame(const replay::Frames& frames, int port, int follower, int32_t frame, int32_t* from = nullptr);

// The random numbers' seed at a match frame: the same each time the frame is shown, and mixed well, so that something
// started every so many frames isn't scattered in a pattern (the game's generator is a plain linear one).
inline uint32_t frame_seed(int32_t frame) {
  uint32_t x = (uint32_t)frame + 0x9E3779B9u;
  x = (x ^ (x >> 16)) * 0x85EBCA6Bu;
  x = (x ^ (x >> 13)) * 0xC2B2AE35u;
  return x ^ (x >> 16);
}

// A stock icon's burst as it is lost, in the display's own space (ifStock_802F8298).
struct HudBurst { int32_t frame; float pos[3]; };
// A sound of the match's (HSD_AudioSFXStartParam's words: match_sounds.h), or, `id` 0x83D61, the end of what plays on
// `track` or as `key`. A sound with a key (an item's held one) takes the place of the last with it.
struct SoundEvent { int32_t frame = 0; int id = 0, volume = 254, pan = 128, track = 0, channel = 7, pitch = 0; uint32_t key = 0; };

class EffectWorld {
public:
  EffectWorld() = default;
  EffectWorld(const EffectWorld&) = delete;
  EffectWorld& operator=(const EffectWorld&) = delete;
  ~EffectWorld() { shared_->models = nullptr; }   // (a thread may still have it as its last: the models are gone)
  // Makes this match the one posed on this thread (match_shared). What seeks, follows or draws does it itself.
  void use() const;
  // EfCoData.dat and the effect files of the characters in `kinds` (internal kinds) into the
  // canvas's guest memory (EfCoData.dat alone is about 1.3 MB).
  bool load(Canvas& canvas, const FighterFiles& files, const std::vector<int>& kinds);
  bool loaded() const { return files_[0] && files_[0]->ok; }
  // The match: its frames (kept by the caller), its fighters, the hits in it. The items the
  // characters' specials make are read from the fighters' data here.
  void set_match(Canvas& canvas, const replay::Frames* frames, FighterLookup fighter, std::vector<HitEvent> hits);
  // A match still being played (the live view). set_live_match: what may be needed of the disc for the fighters in it
  // (`roster`: every character each may be) and, with `items_on`, for any item; it never reads the frames, so it can run
  // on a thread of its own. Then, on the thread that has the frames, a step a frame: follow_live works out what set_match
  // does for a whole match (hits, charges, items in hand, the camera's shakes) for the frames up to `last`, all final,
  // and seek_live is seek with the work of catching up (joined late) spread over the next frames: false until the
  // world is at `frame`, and there is nothing to draw of it yet.
  struct LiveFighter { int port, follower, kind; };
  void set_live_match(Canvas& canvas, const replay::Frames* frames, FighterLookup fighter, const std::vector<LiveFighter>& roster, bool items_on);
  void follow_live(replay::Frames& frames, int32_t last);
  bool seek_live(int32_t frame, int32_t first_frame);
  bool live_ready() const { return loaded() && !(live_match_ && catching_up_); }
  // A lobby player's colour (0xRRGGBB, -1 the port's own): the shield's and the KO blast's, as the game gives them.
  void set_player_color(int port, int rgb);
  // The shakes of the last few seconds (as quakes(), as far as follow_live has come).
  const std::vector<std::pair<int32_t, int>>& live_quakes() const { return live_quakes_; }
  // For tests, without a match: the hits alone.
  void set_hits(std::vector<HitEvent> hits);
  // The world as it stands at the end of `frame` (stepping on, or rebuilt from a little before);
  // `first_frame`: the replay's first.
  void seek(int32_t frame, int32_t first_frame);
  // Draws what the match shows of effects at the frame seeked to: the items the fighters hold and
  // fire, the sword trails, the effect models, then the particles (as the game's GX links draw
  // them, after the fighters).
  void draw(Canvas& canvas, const View3D& view);
  // The same in two steps, for the match's own picture: the platforms' and items' solid parts with the
  // fighters', then the rest after the stage's see-through ones (draw_solid already called this frame).
  void draw_solid(Canvas& canvas, const View3D& view);
  // Mr. Game & Watch's items, whole: after him, before the other fighters.
  void draw_outlined_items(Canvas& canvas, const View3D& view) { use(); if (live_ready()) draw_items(canvas, view, true); }
  void draw_rest(Canvas& canvas, const View3D& view);
  // The particles of GX link 8 (a lost stock icon's burst), which the display's camera draws and the match's doesn't: after
  // the match and the tags, before the display, by MatchHud::view.
  void draw_hud(Canvas& canvas, const View3D& hud_view);
  // Where stock icons go off (MatchHud::stock_bursts; kept: it may grow as a match is played). None: nullptr.
  void set_hud_bursts(const std::vector<HudBurst>* bursts) { hud_bursts_ = bursts; }
  // The entry or respawn platform of `port`'s fighter, if it is on one, flat in `grey` (its share of
  // the fighter's shadow picture).
  void draw_platform_silhouette(Canvas& c, const View3D& view, int port, uint8_t grey);
  // For tests.
  const ParticleSystem& particles() const { return ps_; }
  int live_models() const { return (int)live_.size(); }
  std::vector<int> live_ids() const { std::vector<int> v; for (const Instance& in : live_) v.push_back(in.gfx * 10 + (in.parent + 1)); return v; }
  int trails_drawn() const { return trails_drawn_; }
  int items_drawn() const { return items_drawn_; }

  // Spawns (efSync_Spawn) of the ids hits use, at `pos`. `param`: the extra float some take
  // (a hit spark's damage, a direction).
  void spawn(int id, const float pos[3], float param);
  // spawnHitEffect / ftColl_80078538: what a hit makes.
  void hit(const HitEvent& h);

  // The stage's own particles (Ground_801C1A20's psInitDataBankLoad(0x1E, map_ptcl, map_texg)): its
  // file's bank as bank 30, for what the stage makes of them (Pokemon Stadium's fireworks,
  // grStadium_801D1E20). `stage` the Slippi stage id, `scale` its size (Ground_801C0498). After load.
  // `groups`: the map_head groups the stage creates (StageModel::groups), whose animations' particle
  // keys the stage fires (Battlefield's background lights).
  // `archive`, `base`: the stage's file and where it is in the console's memory (StageModel's, shared).
  bool load_stage(Canvas& canvas, const Archive& archive, uint32_t base, int stage, float scale,
                  const std::vector<int>& groups = {});
  // The stage's blast zones (left, right, top, bottom): where a KO's blast shows.
  void set_blast_zone(float left, float right, float top, float bottom) { blast_[0] = left; blast_[1] = right; blast_[2] = top; blast_[3] = bottom; }
  // The stage's ledges (StageModel::ledges): where a ledge catch's sparkle shows.
  void set_ledges(std::vector<std::array<float, 2>> ledges) { ledges_ = std::move(ledges); }
  // The stage's floor lines (StageModel::floors): fighters lean with a slope they stand on.
  void set_floors(std::vector<StageFloor> floors) { use(); stage_floors() = std::move(floors); }
  // Where Dream Land's tree blows (StageModel::tree_winds).
  void set_tree_winds(const std::array<std::array<float, 4>, 2>& areas) { tree_winds_ = areas; }
  // Battlefield's changes of background (StageModel::bg_changes): each background's particle keys
  // fire from the frame it is made until it is taken away.
  // The stage's animations that start as the match goes (StageModel::emitter_runs), after load_stage.
  void set_stage_runs(Canvas& canvas, const std::vector<StageModel::EmitterRun>& runs);
  // The same as they stand now, in a match still being played: the world goes on from where it is.
  void renew_stage_runs(Canvas& canvas, const std::vector<StageModel::EmitterRun>& runs);
  void renew_stage_changes(std::vector<BgChange> changes) { bg_changes_ = std::move(changes); }
  void set_stage_changes(std::vector<BgChange> changes) { bg_changes_ = std::move(changes); frame_ = INT32_MIN; }
  // A fighter's colour animation at the frame seeked to (its hit flash, a fire hit's flicker, an
  // invincibility blink), as its model shows it; false when none shows.
  bool color_overlay(int port, int follower, ColorOverlay3D& out) const;
  // The picture's flash (lb_0219.c: a hard hit's) at the frame seeked to; false when none.
  bool flash(uint8_t rgba[4]) const;
  // The camera's shakes the match asks for (Camera_RequestQuake): frame and kind (1 small,
  // 2 medium, 3 large), in order of asking: hard hits that send a fighter flying, blast KOs,
  // falls onto the screen, and the fighters' scripts' shake effects (0x513..0x515: a throw's
  // slam, a hard landing in tumble...). After set_match; walks every fighter's scripts once.
  std::vector<std::pair<int32_t, int>> quakes();
  // The match's sounds (effects_sounds.cpp), if wanted: those of the frames the last seek stepped over. None of a seek
  // that had to rebuild the world: what is heard is what plays.
  void want_sounds(bool on) { sounds_on_ = on; if (!on) sounds_.clear(); }
  const std::vector<SoundEvent>& sounds() const { return sounds_; }
  // How low a fighter falls before the warning: the camera's and the blast zone's bottom.
  void set_sound_edges(float camera_bottom, float blast_bottom, float crowd = 0.0f);
  // How long a sound plays, in frames (the crowd's chant starts again as it ends): the bank's word on it.
  void set_sound_length(std::function<int(int id)> frames) { sound_length_ = std::move(frames); }
  // A fighter off the picture in this frame, as the magnifying glass shows it: -1 to the left, 1 to the right, 0 not
  // (nor above or below). The warning starts with the next step.
  static int side_of(const MatchCamera::View& view, const float at[3]);
  void set_off_side(int port, int side) { if (port >= 0 && port < 4) off_side_[port] = side; }

private:
  std::shared_ptr<MatchShared> shared_ = std::make_shared<MatchShared>();
  struct PtclKey { int joint; float frame; int bank, id; float end; bool loop; };   // end, loop: its AObj's
  struct Desc {
    float lifetime = 0;
    uint32_t joint = 0, anim = 0, matanim = 0;
    std::unique_ptr<HsdModel> model;
    std::vector<PtclKey> keys;
  };
  // One effect file (EF_DAT_Entry): its archive (in guest memory at `base`), its particle bank, its
  // effect models (EffectDataTable's descs, by gfx id % 1000).
  struct File {
    bool ok = false;
    Archive archive;
    uint32_t base = 0;
    ParticleBank bank;
    std::vector<Desc> descs;
  };
  // What efLib_Update runs after the animation (EF_Effect::update).
  enum class Update : uint8_t { None, RotYFromDir, RotYZFromFighter, ScaleFromParam, RotYZFromParamDir, Shield,
    ScaleRotYFromFighter, Tornado, Fortress, Cutter, Thrown, JointZ, Screw };
  struct Instance {
    int gfx = 0;                     // file * 1000 + desc
    int parent = -1;                 // the fighter it belongs to (tracks_), -1 none
    float pos[3] = {0, 0, 0}, scale = 1, rot_y = 0, rot_z = 0;
    bool has_scale = false, has_rot_y = false;
    int attach = -1;                 // the parent's joint it follows (RObj position constraint)
    bool attach_orient = false;      // and its orientation (efLib_Create_AttachChild)
    Update update = Update::None;
    float param = 0;
    float off[3] = {0, 0, 0};        // from the joint it follows
    float vel[3] = {0, 0, 0};        // Update::Thrown: moved so each frame, falling by `fall` more
    float fall = 0, rot_x = 0, rot_x_step = 0;
    int shown_in = 0;                // Update::Tornado, Fortress: the state a part of it shows in
    int request = -1;                // HSD_JObjReqAnimAll: its animation goes on from this frame
    bool hitlag_pause = false;       // Fighter_SetEffectHitlagCallbacks: still while its fighter is
    uint32_t item = 0;               // the item it is on (its spawn id + 1), 0 none: at its held joint
    uint32_t item_owner = 0;         // the item that made it (its spawn id + 1): gone with it (efLib_DestroyAll)
    int blaster_of = -1;             // a shot's flash, the blaster's (efSync_Spawn on the item): goes with it
    int shield = 0;                  // a shield's (0x417..0x41A): coloured for its port, faded by light shielding
    int ko_port = -1;                // a KO's blast (0x42B): coloured for the port
    uint16_t lifetime = 0;
    float time = 0;                  // its animation's frame
    std::vector<PsJointRef> joints;  // the joints generators may hang on (made when a key fires)
  };
  // A fighter as the effects see it: the replay's leader or follower of a port, and what the game
  // keeps on it that the replay does not record.
  struct Track {
    int port = 0, follower = 0;
    bool present = false;            // in the frame stepped to
    replay::FighterFrame now;        // the frame stepped to
    bool frozen = false;             // in hitlag this frame (its animation held)
    bool has_gfx = false;            // Fighter::x2219_b0: an action change takes its effects away
    int cmd_vars[4] = {0, 0, 0, 0};
    bool throw_flags[2] = {false, false};   // Fighter::throw_flags_b0, b1
    ScriptRun script;                // its action's script, running
    float rate = 1;                  // its animation's last step
    int age = 0;                     // frames since the action began (not counting hitlag)
    // The sword trail (ftafterimage.c): Fighter::x2100 (-1 off), the ring of the last three places
    // of the blade (base, direction), its next slot, the trail's inner and outer reach.
    int trail_count = -1, trail_next = 0;
    float trail_pos[3][3] = {}, trail_dir[3][3] = {};
    // Fighter::x2101_b0: the trail is the held Beam Sword's (its blade's reach kept as sampled,
    // Fighter::x20F8 and x20FC).
    bool trail_item = false;
    float trail_reach[2] = {0, 0};
    // The blaster (itfoxblaster.c's item variables): shown or put away (1, 0/2), the recoil and the
    // barrel steps as last applied to its joints, and the barrel's direction.
    int blaster_shown = 1, recoil = 0, barrel = 0, barrel_dir = 0, recoil_drawn = 0, barrel_drawn = 0;
    uint32_t blaster_spawn = 0;      // the item it is, to start over with a new one
    float fire_angle = 0;            // Fire Fox's rotateModel
    float lightshield = 0, lightshield_before = 0;   // Fighter::lightshield_amount, mv.co.guard.x2C
    int32_t posed = INT32_MIN;       // the frame its model was last posed at by the effects
    int posed_kind = -1;
    std::map<int, PsJointRef> joint_refs;   // its joints generators hang on
    // Its colour animations (Fighter::x408, its own; x488, the ones whose table entry is flagged),
    // the body state its script last set (event 26), the next of ftData +0x54's parts an effect on
    // "any part" goes to (Fighter::x2220_b0).
    ColAnim col[2];
    // Frame by frame (from the replay's first): a move's charge is full (Charge Shot, Giant Punch, needles,
    // Shadow Ball, Oil Panic): its colours start again with every action (ftData_UnkMotionStates4).
    std::vector<uint8_t> full;
    std::vector<uint8_t> charge;     // and how far it is (Sheik's needles in hand)
    struct ChargeWalk { std::map<int, int> count; int held = 0; bool have = false; replay::FighterFrame before; } charge_walk;   // charge_frames, so far
    int smash_col = -1;              // SmashAttr::x2128 once the script allows a charge (-1 not), and while it is held
    bool smash_held = false;
    int body_state = 0, burn_part = 0;
    bool col_stepped = false;        // this frame's colour animation steps done (an action change's)
    bool anim_end_change = false;    // the action changed as its animation ran out (in Fighter_procAnim)
    // The new action's first events this frame came from an interrupt (the fighter's input phase,
    // after the items' update), and the action the items' update saw the fighter in.
    bool late_events = false;
    int items_saw_action = -1;
    // The hand that holds items (ftData +8 -> +0x10) as posed on the last two frames, by frame & 1:
    // a held item takes the hand's place from the frame before (the items' update comes before the
    // fighters' animation), but in a swing (the fighter moves it after its animation).
    Mtx34 hand_world[2];
    int32_t hand_frame[2] = {INT32_MIN, INT32_MIN};
    bool timed = false;              // invincible or intangible from a timer (Fighter::x198C)
    int smoke = 0;                   // frames to the next puff of a hard hit's flight (mv.co.damage.x8), 0 none
    int32_t grounded = -100000;      // Kirby: when he was last on the ground (Fighter::u.kb.x60)
    int float_gen = -1;              // Peach's float sparkle's generator (its idnum), -1 none
    bool invisible = false;          // a KO has hidden it (Fighter::invisible)
    bool fell_fast = false, near_bottom = false;   // Fighter::fall_fast; x2225_b0: the low warning sounded
    int hurt = 0, held_for = 0, act_age = 0, filled = 0;   // a hit's cry to come (dmg.x1908, x190C); a smash's hold; frames in its action; a special's
    float flown = 0;                 // the knockback the crowd goes by (dmg.x18A4)
    bool gun_up = false;
  };
  // The items of a character the preview draws (ftData +0x48's articles): the model, its scale.
  struct ItemModel {
    std::unique_ptr<HsdModel> model;
    float scale = 1;
    float ray_max = 3;               // a laser's longest stretch (FoxLaserAttr +4)
  };
  struct CharItems {
    ItemModel laser, blaster, illusion;
    float laser_speed = 0;
    // Peach's articles: the turnip (1), the parasol (2), Toad (3). Each its model, the joint the
    // hand holds, its states' animations (the article's state table, +0xC: joint and material).
    struct Article {
      ItemModel item;
      int held = 1;
      uint32_t anims[8] = {}, matanims[8] = {};
      float spin = 0;   // its turn a frame when thrown, before the way it flies (attrs +0xC)
      uint32_t special = 0;   // its own attributes (the article's +4), in the archive it is in
      uint32_t states = 0;    // its states' animations and scripts (the article's +0xC)
    };
    Article turnip, parasol, toad;
    const Archive* data = nullptr;   // the fighter data the articles are in
  };

  File* file(int bank) { return bank >= 0 && bank < ParticleSystem::kBanks ? files_[bank].get() : nullptr; }
  bool load_file(Canvas& canvas, const FighterFiles& files, int bank);
  Desc* desc(int gfx);
  void read_keys(File& f, Desc& d);
  static void read_ptcl_keys(const Archive& a, uint32_t anim, const std::vector<HsdModel::Joint>& joints, std::vector<PtclKey>& out,
                             int first_joint = 0, bool alone = false);
  Instance* create(int gfx, const float pos[3]);
  void pose(Instance& in);
  void fire_keys(Instance& in, float from, float to, bool first);
  void spawn_particle_effect(int bank, int id, const PsJointRef& joint);
  void destroy_effects_of(int track);
  void step(int32_t frame);
  const std::vector<HudBurst>* hud_bursts_ = nullptr;
  void reset(int32_t frame);

  // ---- the fighters (effects_fighters.cpp)
  FighterModel* model_of(Track& t);
  // The camera's shakes over the frames `from` to `to`, and what has to be known of the frames before them.
  struct QuakeWalk {
    struct Fighter { bool present = false; replay::FighterFrame prev{}; int action = -1, breath = 0; };
    std::vector<Fighter> fighters;                             // by track
    std::map<int, std::vector<std::pair<int, int>>> known;     // an item's by kind and state: the frame of the state, how big
    std::map<uint32_t, int> items;                             // by spawn: the state it is in
    struct Due { int32_t frame; uint32_t spawn; int state, kind; };
    std::vector<Due> due;                                      // an item's still to come
    std::map<uint32_t, int32_t> born;                          // Din's Fires: the frame each came
    int charge[4] = {};                                        // by port: how many frames the last one grew
  };
  void quakes(int32_t from, int32_t to, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out);
  void hit_quakes(const Track& t, const replay::FighterFrame& was, const replay::FighterFrame& now, int32_t f, std::vector<std::pair<int32_t, int>>& out);
  // A throw letting go of its victim at `f`, by its thrower's script: the hitstun it gives (-1: none lets go then).
  float throw_release(const Track& victim, const replay::FighterFrame& was, int32_t f);
  void script_quakes(int32_t from, int32_t to, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out);
  void code_quakes(const replay::ItemFrame& it, int was, int32_t frame, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out);
  void item_quakes(int32_t from, int32_t to, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out);
  // The gusts over the same frames, found on the same walk: a fighter's, an item's, the stage's.
  void fighter_gusts(const Track& t, FighterModel& m, const replay::FighterFrame& f, int32_t frame, bool changed, float from);
  void stage_gusts(int32_t from, int32_t to);
  void joint_gust(const Track& t, FighterModel& m, int32_t frame, int joint, const float* offset, float dx, int aged, int life, float strength, float fade, float pulse);
  std::array<std::array<float, 4>, 2> tree_winds_{};
  // What the fighters in the match and the item kinds in it (`kinds`, by number) need of the disc.
  void load_match(Canvas& canvas, const std::vector<LiveFighter>& roster, const std::vector<bool>& kinds);
  void publish_match();   // what the fighters' poses read of it (effects_fighters.cpp's own)
  void step_stage_only(int32_t frame);
  bool live_match_ = false, catching_up_ = false, live_begun_ = false;
  int32_t live_followed_ = INT32_MIN, stage_warm_ = INT32_MIN;
  DepthWalk live_depths_;
  QuakeWalk live_walk_;
  std::vector<std::pair<int32_t, int>> live_quakes_;
  std::map<int, uint8_t> item_attr0_;   // each item kind's attributes' first byte (how a hand holds it)
  FighterModel* posed(Track& t);
  bool joint_world(Track& t, int joint, Mtx34& out);
  PsJointRef joint_ref(int track, int joint);
  void refresh_joint_refs(Track& t);
  void step_fighter(int index);
  void fighter_event(int index, int op, const uint32_t* w, bool spawn);
  void gfx_event(int index, int gfx, int part, bool common, bool destroy, const float offset[3], const float range[3]);
  void special_entered(int index, int prev_action);
  void step_specials(int index, bool changed, int prev_action);
  void item_effects(int32_t frame);
  PsJointRef item_ref(const replay::ItemFrame& it);
  const replay::ItemFrame* item_on(int32_t frame, uint32_t spawn) const;
  int article_anim(const replay::ItemFrame& it) const;   // the animation its state plays, -1 none
  bool item_hit(int kind, int state, int* element, int* severity, int* sound = nullptr) const;   // its script's first hitbox
  int floor_gfx(const Track& t, int what);   // the floor's own effect: 0 a dash, 1 a landing, 2 a fall on it; -1 none
  bool body_box(Track& t, float lo[2], float hi[2]);   // the box it collides with, from its position
  void common_entered(int index, int prev_action);
  void sample_trail(Track& t);
  void sample_item_trail(Track& t);
  void step_items(int32_t frame);
  void* ef_sync(int gfx, int track, int joint, const float* pos, const float* f1, const float* f2, int joint2 = -1);
  void draw_items(Canvas& c, const View3D& view, bool outlined = false);   // those with an outline (Mr. Game & Watch's), or the others
  void draw_trails(Canvas& c, const View3D& view);
  bool keep_gfx(int kind, int from, int to) const;
  void step_shield(int index, bool changed, int prev_action);
  // The colour animations (effects_colanim.cpp).
  void load_colanims(const FighterFiles& files);
  bool start_colanim(int index, int entry, int frames);
  void reset_colanim(int index, int entry);
  void step_colanims(int index);
  void hit_colanim(const HitEvent& h);
  void shield_struck(int index, int gfx);
  void charge_frames(Track& t, int32_t last);   // on from where it stopped
  bool charge_full(const Track& t, int32_t frame) const;
  void clear_flag_colanim(int index);
  void start_flash(int kind, int frames);
  void step_kos(int index);
  // The sounds (effects_sounds.cpp).
  bool sounds_on_ = false;
  std::vector<SoundEvent> sounds_;
  uint32_t sound_draws_ = 0;
  // The game's own dice (HSD_Rand), from the seed the replay has for each frame: rolled by what comes first in a frame
  // (the fighters' scripts), so what those pick is what the game picked. Without seeds (old replays), picks of our own.
  uint32_t dice_ = 0;
  bool dice_on_ = false;
  void take_dice();
  uint32_t roll() { return (dice_ = dice_ * 214013u + 2531011u) >> 16; }
  float sound_low_ = -1e9f, sound_low_back_ = -1e9f;
  float sound_hurt_[2] = {1e9f, 1e9f};   // +0x208, +0x20C: how long a stun has it cry out
  int sound_hold_ = 1000;                // +0x7C8: a smash held this long sparkles
  float sound_fall_[2] = {1e9f, 1e9f};   // ftCommonData +0x1F0, +0x1F4: how hard a fall sounds
  struct ItemRun { int state = -1, age = 0, life = 0, owner = -1; float vx = 0, vy = 0, x = 0, y = 0; uint32_t held = 0; int kind = -1; float left = 0; int loop = 0; ScriptRun run; const Archive* data = nullptr; };
  std::map<uint32_t, ItemRun> item_runs_;   // by spawn id
  // The crowd (sfx/crowdsfx.c, its settings in PlCo.dat): the last hit by `by`, its force, how long ago; the chant for a
  // player: whose, which, how often it was called; and how long it has been quiet.
  struct Crowd { int by = -1, since = 0x10000, fan = -1, quiet = 0, chant = 0, calls = 9, until = 0; bool stop = false; float force = 0; };
  Crowd crowd_;
  float crowd_set_[17] = {100, 130, 160, 1.3089969f, 2.0071287f, 0.8f, 60, 100, 1200, 3, 9, 15, -10, -30, -80, 3, -30};
  float floor_box_[3] = {0, 0, 0};       // the floors' left, right and lowest
  std::function<int(int)> sound_length_;
  int off_side_[4] = {}, off_first_ = -1, off_count_ = 0;
  int32_t clanked_ = INT32_MIN;
  std::vector<std::pair<int32_t, int>> ko_heard_;   // the KOs' sounds: when, which
  int crowd_level(float force) const;
  void crowd_plays(int id);
  void crowd_hit(int by, int victim, float force);
  void crowd_far(int index);
  void crowd_step();
  void crowd_met();
  void off_screen_warning();
  void passed_action(int index, int state, float until = 0.0f);
  static bool on_floor(const replay::FighterFrame& f);
  bool power_shield(const Track& t) const;
  void special_sounds(int index, bool changed, const replay::FighterFrame* was);
  void flag_sound(int index, int which, int value);
  void thrown_shot_sound(int index);
  void item_code_sounds(const replay::ItemFrame& it, ItemRun& r, bool made, bool entered);
  int sound_pick(int n);
  void sound(int id, int track = 0, int channel = 7, int volume = 127, int pan = 64, uint32_t key = 0);
  int fighter_sound_id(const Track& t, int id);
  void fighter_sound(const Track& t, int how, int id, int volume = 127, int pan = 64);
  int own_sound(const Track& t, uint32_t which);
  bool floor_sound(const Track& t, int what, int ids[4], bool* common) const;
  void script_sound(int index, int op, const uint32_t* w);
  void action_sounds_stop(int index);
  void fighter_sounds(int index, bool changed, const replay::FighterFrame* was);
  void step_fast_fall(int index, const replay::FighterFrame& was);
  void ko_sounds(int index);
  void hit_sound(const HitEvent& h);
  void play_hit(int id);
  void item_sounds(int32_t frame);
  uint32_t item_script(const replay::ItemFrame& it, const Archive** data, uint32_t* anim_joint = nullptr) const;
  void match_sounds(int32_t frame);
  void step_sounds(int32_t frame);
  float own_float(const Track& t, uint32_t offset, float fallback) const;
  float own_int(const Track& t, uint32_t offset) const;
  static float common_float(const FighterModel& m, uint32_t offset, float fallback);
  float shield_size(const Track& t, const FighterModel& fm) const;
  void apply_shield_look(Instance& in);
  const CharItems* items_of(int kind) const;

  std::unique_ptr<File> files_[ParticleSystem::kBanks];
  int stage_ = -1;
  float stage_scale_ = 1.0f;
  void step_stage(int32_t frame);
  // The stage's model groups whose animations have particle keys (grLib's particle callback: a
  // generator of the stage's bank hung on the joint), e.g. Battlefield's background lights.
  struct StageEmitter {
    std::unique_ptr<HsdModel> model;
    uint32_t anim = 0;
    std::vector<PtclKey> keys;
    std::vector<PsJointRef> refs;   // by joint, made as a key first needs one
    int group = -1;                 // its map group
    bool timed = false, loop = true, alone = false;   // set_stage_runs': only while one of `runs` lasts
    int joint = 0;
    std::vector<std::pair<int32_t, int32_t>> runs;
    StageModel::EmitterRun code;    // what the stage's code starts (code.effect), and `ends`, `archive`, `root`
    const Archive* archive = nullptr;
    int32_t started = INT32_MIN;    // code.effect: the run it was started in
    uint16_t gen = 0;               // and the generator, by its number
    std::vector<int32_t> puffs;     // Puffs: when, from the run's start
  };
  void start_code_effect(StageEmitter& e, int32_t frame, int32_t made);
  std::vector<BgChange> bg_changes_;
  std::vector<StageEmitter> emitters_;
  void step_emitters(int32_t frame); 
  ParticleSystem ps_;
  std::vector<Instance> live_;
  std::vector<HitEvent> hits_;
  int32_t frame_ = INT32_MIN;   // the frame the world stands at
  int32_t first_ = 0;
  float ftcommon_kb_limit_ = 180.0f;   // ftCommonData +0x3F0: harder hits get the big spark
  int ftcommon_spark_odds_ = 4;        // +0x3F4: one in this many hits gets the extra sparks
  float ftcommon_fall_ = 0;            // +0x564: the damage a script's hit spark (0x3E8) is sized by
  // The shield's settings (ftCommonData): the trigger's dead zone (+0x10), full health (+0x260),
  // the smallest share of its size (+0x264), its size pressed fully and lightly (+0x2D4, +0x2D8),
  // its alpha pressed fully (+0x2F4); and the colours by port (ftLoadCommonData +0x48).
  float trigger_deadzone_ = 0.3f, shield_full_ = 60, shield_min_ = 0.15f, shield_hard_ = 1, shield_light_ = 0.5f, shield_alpha_ = 64;
  uint8_t shield_colors_[4][3] = {{0xF2, 0x59, 0x59}, {0x66, 0x66, 0xFF}, {0xFF, 0xBF, 0x40}, {0x4D, 0xE6, 0x4D}};
  // The colour animations' tables (PlCo.dat's ftLoadCommonData +0x18; LbBf.dat's), the picture's
  // flash and what it shows this frame; a KO's blast colours by port (+0x48, +0x4C) and size (+0x4F4).
  Archive common_, lbbf_;
  ColAnimTable fighter_col_, flash_col_;
  ColAnim flash_;
  uint8_t flash_rgba_[4] = {};
  bool flash_on_ = false;
  uint8_t ko_colors_[2][4][3] = {{{0xFF, 0x80, 0x80}, {0x80, 0x80, 0xFF}, {0xFF, 0xE0, 0x80}, {0x80, 0xFF, 0x80}},
                                 {{0xFF, 0x00, 0x00}, {0x00, 0x00, 0xFF}, {0xFF, 0xC0, 0x00}, {0x00, 0xC0, 0x00}}};
  float ko_scale_ = 0.8f;
  std::vector<std::array<float, 2>> ledges_;
  float blast_[4] = {-250, 250, 200, -100};
  size_t made_from_ = 0;              // the first of the effect models ef_sync made last (to live_'s end)
  int last_made_ = -1;                 // the effect model ef_sync made last (index in live_), -1 none
  Canvas* canvas_ = nullptr;

  const replay::Frames* frames_ = nullptr;
  FighterLookup lookup_;
  std::vector<Track> tracks_;
  std::map<int, CharItems> items_;     // by internal kind
  float ftcommon_bounce_ = 0.0f;           // ftCommonData +0x1E8
  float smoke_speed_[5] = {1e9f, 1e9f, 1e9f, 1e9f, 1e9f};   // ftCommonData +0x568: how fast a hard hit's flight is, slowest first,
  int smoke_wait_[4] = {0, 0, 0, 0};                        // and +0x57C: the frames between its puffs
  int smoke_wait(const replay::FighterFrame& f) const;
  // Of every item kind the fighters bring, drawn by code of its own or not: its scripts, and the effects it ends with
  // (ItemAttr +0x64 when its time is up, +0x68 when it strikes something: Item_8026A8EC).
  struct ItemFacts { const Archive* data = nullptr; uint32_t scripts[8] = {}; int ends[2] = {-1, -1}; uint32_t item = 0, special = 0, anims[8] = {}; };
  std::map<int, ItemFacts> item_facts_;
  // The particle keys in the items' own animations (kind << 8 | animation), and the joints they are made on, by spawn id.
  std::map<int, std::vector<PtclKey>> article_keys_;
  std::map<uint32_t, std::map<int, PsJointRef>> key_joints_;
  void article_keys(const replay::ItemFrame& it, int32_t frame);
  bool dol_word(uint32_t at, uint32_t* out) const;   // main.dol's
  int ground_kind_ = -1;                  // the game's own number for the stage
  std::vector<uint8_t> floor_material_;   // by collision line (coll_data's flags)
  std::map<uint32_t, PsJointRef> item_joints_;   // items generators hang on (Toad's spores), by spawn id
  // The common items the match has (ItCo.dat's itPublicData +4: Peach's Bob-omb, Mr. Saturn and
  // Beam Sword pulls), by item kind, and the archive they are in.
  FighterFiles disc_;
  std::unique_ptr<Archive> item_archive_;
  std::map<int, CharItems::Article> common_items_;
  void load_common_items(Canvas& canvas, const std::vector<bool>& wanted);
  // Every other article a fighter's file registers (effects_articles.cpp): by item kind, the model,
  // the fighter file it is in, its attributes' flags (+1), spin (+0xC) and size (+0x60), the joint a
  // hand holds and the joint it spins on, and its states' animations (joint and material).
  static constexpr int kArticleAnims = 20;
  struct FighterArticle {
    std::unique_ptr<HsdModel> model;
    const Archive* data = nullptr;
    int fighter = -1;   // internal kind
    uint8_t attr1 = 0;
    float spin = 0, scale = 1;
    int held = 0, spin_joint = 0;
    uint32_t item = 0;      // its item attributes (the article's first word: ItemAttr)
    uint32_t special = 0;   // its own attributes (the article's +4)
    std::vector<uint8_t> line_joints, body_joints;   // drawn with an outline: its joints and the body's (it_8027CE64)
    uint32_t anims[kArticleAnims] = {}, matanims[kArticleAnims] = {}, scripts[kArticleAnims] = {};
    std::vector<int8_t> states;   // what each state plays, from the program's own tables (the items no fighter brings)
  };
  std::map<int, FighterArticle> articles_;
  // The stage's file (its own items: `itemdata`), kept by the caller; and ItCo, for the items load_common_items has no
  // code of its own for.
  const Archive* stage_archive_ = nullptr;
  uint32_t stage_base_ = 0;
  std::unique_ptr<Archive> other_items_;
  bool item_file(std::vector<uint8_t>& out) const;   // ItCo, by the disc's language
  std::vector<int8_t> item_states(int kind) const;
  static bool common_item_kind(int kind);   // one of the common items with code of its own
  bool add_article(Canvas& canvas, const Archive& d, uint32_t& base, uint32_t art, int kind, int fighter);
  float spin_step_ = 15.0f;   // itCommonData +0x68
  static bool own_article_code(int kind);
  // How the hand was turned that threw a boomerang, by its spawn id: worked out once a throw.
  struct Throw { int32_t frame = 0; float rot[3] = {0, 0, 0}; };
  std::map<uint32_t, Throw> throws_;
  void load_articles(Canvas& canvas, const std::vector<LiveFighter>& roster, const std::vector<bool>& seen);
  HsdModel* pose_article(const replay::ItemFrame& it);
  // The platforms fighters stand on as they come in (ftCommon_SetAccessory, Fighter::x20A0): at the
  // start (EntryStart, EntryEnd: ftLoadCommonData +0x40) and after a KO (Rebirth, RebirthWait: +0x20
  // -> the model and its animation, played from the start and looping).
  std::unique_ptr<HsdModel> entry_platform_, rebirth_platform_;
  uint32_t rebirth_anim_ = 0;
  void load_platforms(Canvas& canvas);
  void draw_platforms(Canvas& c, const View3D& view);
  HsdModel* pose_platform(Track& t);
  // A common item posed for the frame stepped to (its state's animation, in its holder's hand or
  // where it is, the Bob-omb's swelling, the Beam Sword's blade): its model, or null.
  HsdModel* pose_common_item(const replay::ItemFrame& it);
  float bomb_fall_spin(const replay::ItemFrame& it, float thrown) const;
  // The Beam Sword's blade (itsword.c's item variables), stepped as the game steps it: its length
  // when swung (xDE4: script event 45 sets where it goes, over so many frames), drawn out in a hand
  // (xDFC), the glow's swell while held (xE14), each going a step a frame toward where it is set to
  // go; and the blade's joint after the item's update, where the holder's trail takes it from on
  // the next frame (the fighters update before the items).
  struct Ramp {
    float value = 1, step = 0, to = 1;
    void go(float target, float frames) { to = target; step = (target - value) / frames; }
    void tick() {
      value += step;
      if ((step > 0 && value > to) || (step < 0 && value < to)) { value = to; step = 0; }
    }
  };
  struct SwordSim {
    int state = -1;
    int32_t seen = 0;
    Ramp len, out;
    Ramp glow{0, 0, 0};
    int glow_n = 0, glow_to = 0, glow_dir = 0;
    // Script event 45 from the holder this frame (mode 0 longer, 1 back; -1 none): the item has
    // already had its update when the fighter's script runs, so it takes effect after it.
    int pend_mode = -1;
    float pend_to = 1, pend_frames = 1;
    bool blade_ok = false;
    float blade_pos[3] = {}, blade_dir[3] = {};
  };
  std::map<uint32_t, SwordSim> swords_;   // by spawn id
  float sword_glow_[2] = {0.0f, 0.05f};    // the glow's least and most (attributes +0x10, +0x14)
  int sword_glow_frames_ = 10;             // frames to go between them (+0x18)
  SwordSim& sword_sim(const replay::ItemFrame& it);
  const Mtx34* item_hand(Track& t);
  void remember_hands();
  SwordSim* held_sword(int port);
  void step_swords();
  int trails_drawn_ = 0, items_drawn_ = 0;
};

}  // namespace launcher
