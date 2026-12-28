// The replay library: what the launcher's replay pages show. Summaries of every .slp in the replay
// folder (kept in an index beside them so the list opens at once), a game's statistics in the
// manner of Slippi's own (kills, openings and conversions, neutral wins and counter hits, actions,
// inputs, L-cancels), and clips saved as replays of their own. Plain C++ on bytes: no game, no
// windowing, so it is tested on its own (tests/replay_library_test.cpp).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "replay_combos.h"

namespace replay {

constexpr int32_t kFirstFrame = -123;   // Slippi's first frame (the countdown); frame 0 is "GO"

struct PlayerSummary {
  bool present = false;
  int port = 0;                 // 0-3
  int character = -1;           // external id (character select screen order)
  int color = 0;
  int type = 3;                 // 0 human, 1 CPU, 3 none
  int team = 0;                 // team id (0 red, 1 blue, 2 green) when the game is a team game
  std::string name, code;       // display name and connect code (online), "" offline
  int start_stocks = 0, end_stocks = 0;
  float end_percent = 0;
  int placement = -1;           // 0 first ... (from the game end, Slippi 3.13+), -1 unknown
};

// A part of a replay for Training CE's Lab (lab_parts.h), in a clip's metadata (labYou, labStill).
struct LabMark {
  bool set = false;
  int you = 0;                  // the player's port
  bool still = false;           // the opponent stands still in place of repeating the match
};

struct Summary {
  std::string path;             // UTF-8
  uint64_t size = 0;
  int64_t mtime = 0;            // the file's own modification time (seconds); with size, the index key
  bool ok = false;
  std::string version;          // "3.20.0"
  int stage = 0;                // Slippi stage id
  int timer = 0;                // the match's time limit (seconds; the game start's game info +0x10)
  bool frozen_stadium = false;  // the game start's isFrozenPS (Slippi 2.0+)
  // The game info's first bytes (StartMeleeRules' bit fields: the match kind, the HUD's count of
  // places, the timer's kind...) and whether it is a team game.
  uint8_t rules[4] = {};
  bool teams = false;
  PlayerSummary players[4];
  int32_t last_frame = kFirstFrame;
  int end_method = 0;           // 0 unresolved, 1 time, 2 game, 7 no contest (L+R+A+Start)
  int lras = -1;                // who quit with L+R+A+Start
  int winner = -1;              // port, -1 none (no contest, a tie, an unfinished file)
  std::string start_at;         // metadata startAt ("2026-11-17T22:20:34Z"), empty if absent
  std::vector<int32_t> clips;   // frames marked with the clip buttons (metadata clipFrames)
  int clip_start = kFirstFrame; // a saved clip: the frame it starts at (metadata clipStart)
  LabMark lab;                  // the clip is a part for the Lab (not kept in the index: they aren't in the replay folder)
  int phillip_port = -1;        // a port Phillip's AI played (metadata phillipPort: the first of them)
  int phillip_ports = 0;        // every port it played, a bit a port (metadata phillipPorts; older replays: the one)
  std::string phillip_model;
  bool finished = false;        // the file was closed (its raw length is written)
  double seconds() const { return (double)(last_frame - kFirstFrame + 1) / 60.0; }
};

// Reads one replay's summary (the whole file is read once; frames are skipped).
bool summarize(const std::string& path, Summary& out, std::string* why = nullptr);

// Every replay in `folder` and its subfolders, newest first. The index (.replay-index in that
// folder) is reused for files whose size and time have not changed; new ones are read and the
// index written again. progress(done, total) may be called as files are read.
std::vector<Summary> scan(const std::string& folder, void (*progress)(size_t, size_t) = nullptr);

// A folder the replay list shows, and where its index is kept: empty, `.replay-index` in the folder itself (our
// own); otherwise that file (Slippi's folders: nothing is written into them).
struct Folder {
  std::string path, index;
  bool operator==(const Folder& o) const { return path == o.path && index == o.index; }
};
// The replays of several folders, read on a thread of its own: a Slippi folder can hold gigabytes that have never
// been read. What the indexes know is there at once, the rest comes as it is read. A replay reached through two
// folders is there once.
class Library {
public:
  explicit Library(std::function<void()> on_thread = {}) : on_thread_(std::move(on_thread)) {}   // called first on the thread (its priority)
  ~Library();                                // stops after the file being read; what was read is kept in the indexes
  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;
  // Looks through the folders again; returns at once.
  void refresh(const std::vector<Folder>& folders);
  // Until the first list is there (every file found, what the indexes know read), at most `ms`.
  void wait_first(int ms);
  std::vector<Summary> list() const;         // newest first
  uint64_t generation() const;               // changes when list() or reading() does
  bool reading(size_t* done, size_t* total) const;   // files no index knew are being read, or nothing is listed yet (total 0)
private:
  void run();
  void pass(const std::vector<Folder>& folders);
  bool stopping() const;
  void publish(std::vector<Summary> all, size_t done, size_t total);
  std::function<void()> on_thread_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::thread thread_;
  std::vector<Folder> folders_;
  std::vector<Summary> list_;
  uint64_t generation_ = 0;
  size_t done_ = 0, total_ = 0;
  bool again_ = false, stop_ = false, first_ = false;
};
// Where Slippi keeps its replays, from the text of the Slippi Launcher's own settings file (may be empty) and the
// player's Documents folder: its replay folder (Documents\Slippi unless it was changed) and the extra ones it lists.
std::vector<std::string> slippi_folders(const std::string& launcher_settings, const std::string& documents);

// ---- statistics ----------------------------------------------------------------------------------
struct Move { int32_t frame = 0; int move = 0; float damage = 0; };
struct Conversion {
  int attacker = 0, defender = 0;     // ports
  int32_t start = 0, end = 0;         // frames
  float start_percent = 0, end_percent = 0;
  std::vector<Move> moves;
  bool killed = false;
  enum Opening { Unknown, NeutralWin, CounterHit, Trade } opening = Unknown;
};
// With three or four players (Slippi counts openings only with two) they go to the last hitter, never a teammate.
struct PlayerStats {
  int port = -1;
  int kills = 0, deaths = 0, self_destructs = 0;
  float damage_done = 0, damage_taken = 0, peak_percent = 0;
  int openings = 0, successful = 0;   // conversions started, and those with more than one hit
  int neutral_wins = 0, counter_hits = 0, trades = 0, beneficial_trades = 0;
  int rolls = 0, air_dodges = 0, spot_dodges = 0, wavedashes = 0, wavelands = 0, dash_dances = 0, ledge_grabs = 0;
  int inputs = 0, digital_inputs = 0;
  int l_cancels = 0, l_cancel_misses = 0;
  double inputs_per_minute = 0, digital_per_minute = 0;
  double openings_per_kill() const { return kills ? (double)openings / kills : 0; }
  double damage_per_opening() const { return openings ? damage_done / openings : 0; }
};
struct Stats {
  bool ok = false;
  Summary summary;
  std::vector<PlayerStats> players;           // one per present player, port order
  std::vector<Conversion> conversions;        // in start order
  std::vector<Combo> combos;                  // the same, told apart more strictly (replay_combos.h)
  // Each frame's percent and stocks per port, for the timeline's graph (index: frame - kFirstFrame).
  std::vector<float> percent[4];
  std::vector<uint8_t> stocks[4];
  std::vector<int32_t> deaths[4];             // frames a port lost a stock
};
bool compute_stats(const std::string& path, Stats& out, std::string* why = nullptr);
// The same from a match's events in memory (the payload sizes event first, as in a file's raw element).
bool compute_stats(const std::vector<uint8_t>& stream, Stats& out, std::string* why = nullptr);

// ---- frames (the preview) ----------------------------------------------------------------------------
// One character's state at the end of a frame, as the post-frame update records it.
struct FighterFrame {
  bool have = false;
  int character = -1;           // internal kind (post +0x07): Popo and Nana, Zelda and Sheik apart
  uint16_t action = 0;          // action state
  float x = 0, y = 0;           // position
  float facing = 1;             // +1 right, -1 left
  float percent = 0;
  float action_frame = 0;       // the action's animation frame (Slippi 0.2.0+)
  uint8_t stocks = 0;
  bool airborne = false;
  uint8_t jumps = 1;            // jumps it has left (Slippi 2.0+)
  int ground = -1;              // the stage's collision line it last stood on (Slippi 2.0+), -1 unknown
  // For the hit effects: who hit it last (port, 6 none) and its hitstun (the misc value while in a
  // damage state, Slippi 2.0+).
  uint8_t last_hit_by = 6;
  float hitstun = 0;
  // Hitlag frames left at the end of the frame (Slippi 3.8+; -1 when the replay has none).
  float hitlag = -1;
  // Its hurtboxes this frame (Slippi 2.1+): 0 vulnerable, 1 invincible, 2 intangible.
  uint8_t hurtbox = 0;
  // For the shield: its health (60 full) and the analog trigger as the game read it this frame
  // (pre-frame update: the processed value, 0..1).
  float shield = 60;
  float trigger = 0;
  bool lr = false;   // L or R pressed all the way (its button), as the controller sent it
  bool a = false;    // A held, as the game read it (pre-frame update: the processed buttons; Z counts): a smash is held with it
  // The control stick as the game read it this frame (pre-frame update: processed, -1..1): the
  // shield's tilt follows it.
  float stick_x = 0, stick_y = 0;
  // Its own horizontal speed in the air (post-frame update: self-induced air x speed, Slippi 3.5+;
  // Fighter::x80): a fall leans with it.
  float air_vx = 0;
  // The rest of its speeds (post-frame update, Slippi 3.5+): its own in the air upward (Fighter
  // x84) and the knockback's (x8C, x90).
  float air_vy = 0, kb_vx = 0, kb_vy = 0;
  // Its own speed along the ground (post-frame update +0x45, Slippi 3.5+: Fighter gr_vel).
  float ground_vx = 0;
  // The animation the game played (post-frame update +0x4D, Slippi 3.11+: Fighter anim_id, the
  // motion's index; Wait's idle picks among several at random); -1 when the replay has none.
  int anim = -1;
  // How deep it stands (Fighter cur_pos.z). Not in the replay: the preview works it out
  // (fighter_depths, effects.h: fighters standing in each other are pushed apart in depth, a
  // grabbed one hangs at its grabber's hand), 0 until then.
  float z = 0;
};
// One item (a projectile, a held item...) at the end of a frame, from its item update.
struct ItemFrame {
  uint16_t kind = 0;            // internal item kind
  uint8_t state = 0;
  uint32_t spawn = 0;           // spawn id: the same item across frames
  float x = 0, y = 0, facing = 1;
  float vx = 0, vy = 0;         // velocity
  float timer = 0;              // frames it has left (Item::xD44_lifeTimer)
  int owner = -1;               // port, -1 unknown (Slippi 3.6+)
  uint8_t misc[4] = {};         // its own values (Slippi's misc bytes: [1] a turnip's face...)
};
// Fountain of Dreams: a side platform's height as it moves (Slippi 3.18+'s event 0x3F, written on
// each frame the game sets it: grIzumi_801CC358's xD0). `platform`: 0 the right one, 1 the left.
struct FodPlatform {
  int32_t frame = 0;
  uint8_t platform = 0;
  float height = 0;
};
// What a stage does that its random numbers decide, as it happens (Slippi 3.18+'s events 0x40 and 0x41,
// written on the frames it changes): Dream Land's wind (`what` 0 none, 1 to the left, 2 to the right:
// grOldPupupu_802113E0's xDC), Pokemon Stadium's change of ground (`what` its step, grStadium_801D4548's
// xDC: 0 waiting, 2-3 announced, 4 the old one sinks, 5 the new one rises, 6 done; `kind` the ground it
// is or turns into: 3 fire, 4 grass, 5 none, 6 rock, 9 water).
struct StageEvent {
  int32_t frame = 0;
  uint8_t what = 0, kind = 0;
};
struct Frames {
  bool ok = false;
  int stage = 0;                                // Slippi stage id
  int timer = 0;                                // the time limit (seconds), 0 none
  bool frozen_stadium = false;                  // Summary::frozen_stadium
  bool stadium_box = false;                     // the match had Slippi's PSCameraIndependentMonitor (its code list has it): stadium_screen.cpp
  uint8_t rules[4] = {};                        // the game info's first bytes (Summary::rules)
  bool teams = false;
  int32_t first = kFirstFrame, last = kFirstFrame;
  // Per port, the leader [0] and the follower [1] (Nana), index frame - first.
  std::vector<FighterFrame> fighters[4][2];
  // Each frame's items (Slippi 3.0+; empty before), index frame - first.
  std::vector<std::vector<ItemFrame>> items;
  // Fountain of Dreams' platform heights, in the replay's order (Slippi 3.18+; empty before).
  std::vector<FodPlatform> fod_platforms;
  uint32_t stage_changes = 0;                   // goes up with each of those below (one can take another's place)
  std::vector<StageEvent> wind, grounds;        // Dream Land's, Pokemon Stadium's (Slippi 3.18+; empty before)
  // The game's random seed as the match is set up (the game start's) and at the start of each
  // frame (the frame start's, Slippi 2.2+; index frame - first), and whether items spawn (the game
  // info's item spawn rate is not "off"): what a stage draws from the random numbers on its own
  // (Battlefield's change of background) can be worked out again from these.
  bool has_seeds = false, items_on = false;
  uint32_t start_seed = 0;
  std::vector<uint32_t> seeds;
  const FighterFrame* at(int port, int follower, int32_t frame) const {
    const auto& v = fighters[port & 3][follower ? 1 : 0];
    if (frame < first || frame - first >= (int32_t)v.size()) return nullptr;
    const FighterFrame& f = v[(size_t)(frame - first)];
    return f.have ? &f : nullptr;
  }
};
bool load_frames(const std::string& path, Frames& out, std::string* why = nullptr);

// A match's frames as it is played (a lobby room's match, lobby_watch.h): the caster's stream (the payload sizes
// event, then the events) handed in as it comes. frames() grows as frames come (Frames::last the newest); finalized()
// is the newest frame the caster's game can no longer roll back (the bookend's, Slippi 3.7+).
struct LiveFile;
class LiveFrames {
public:
  void append(const uint8_t* bytes, size_t size);
  bool started() const { return summary_.ok; }   // the game start is in (summary(): stage, characters, colors)
  const Summary& summary() const { return summary_; }
  const Frames& frames() const { return *out_; }
  // Where the frames go (the replay preview's own Frames), before the first append; its own by default.
  void set_target(Frames* f) { out_ = f ? f : &frames_; }
  int32_t finalized() const { return finalized_; }
  bool ended() const { return ended_; }
  bool broken() const { return broken_; }
private:
  std::shared_ptr<LiveFile> file_;
  size_t pos_ = 0;
  Summary summary_;
  Frames frames_;
  Frames* out_ = &frames_;
  int32_t finalized_ = kFirstFrame - 1;
  bool ended_ = false, broken_ = false;
};

// ---- clips ------------------------------------------------------------------------------------------
// Writes a replay holding the game from its start up to `end` (a Slippi replay is played from its
// first frame, so nothing before the clip can be left out), with a game end after it and the
// metadata's clipStart = `start`: players and tools that know it begin there.
bool write_clip(const std::string& source, int32_t start, int32_t end, const std::string& dest, std::string* why = nullptr,
                const LabMark* lab = nullptr);

// "3:24" for a count of frames.
std::string clock(int32_t frames);

}  // namespace replay
