// Spectating a lobby room in a window over the lobby or the room's select (docs/spectating-rework-2026-12-23.md): the window's opening, its boot
// (a blue scan, during which the match is loaded), the wait between matches, the timeline and looking back, and what its
// buttons ask for. No game, network or drawing code here (tests/launcher_menu/spectate_test.cpp): lobby_screen.cpp draws
// it, source_host.cpp plays the match and does what it asks. The notices over it are solo practice's (lobby_practice.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace launcher::spectate {

// The window on the 640x480 picture, a border kB wide all round its 4:3 screen.
inline constexpr float kB = 12, kX0 = 48, kY0 = 17, kX1 = 592, kY1 = 431;
// The timeline's box and its track.
inline constexpr float kBarX0 = 68, kBarX1 = 572, kTrackX0 = 106, kTrackX1 = 472, kBarY0 = 392, kBarY1 = 411;
inline constexpr int32_t kFirst = -123;       // a match's first frame
inline constexpr int32_t kStep = 300;         // left and right: 5 seconds
inline constexpr int32_t kBehind = 30;        // further back than this is "behind"
// In 60ths: the window opens and closes; the boot's steps (a line, it parts, the scanner, ready to lock) and the lock.
inline constexpr int kOpen = 16, kShut = 12, kOff = 17, kLine = 7, kPart = 16, kScan = 28, kReady = 52, kLock = 44, kDark = 14, kFade = 16, kBlack = 12;
// The victory after a match: the sides come together, then the room window's result (LobbyAnim::Room::result, 242 frames);
// it stays while the players are on their results, and goes.
inline constexpr int kMeet = 14, kVictory = kMeet + 242, kVictoryOut = 12;

float ease(float u);                          // 0 to 1, soft at both ends
float out(float u);                           // 0 to 1, fast at first
std::string clock(int32_t frame);             // 1:05 into the match

// What the window is told, each step.
struct Sees {
  uint32_t match = 0;          // the room's match to show, a number of its own; 0: none on
  bool loaded = false;         // its picture is where it is meant to be (`now`)
  int32_t now = kFirst, live = kFirst;        // the frame shown, and where the players are
  size_t clips = 0;            // moments kept so far, and the last one
  int32_t clip = 0;
  bool won = false;            // the match that ended has a winner to show (Room::finish)
  bool on_results = false;     // and its players are still on its results
  bool can_line = false;       // the line can be joined or left, or their port played on or sat out
  bool asked = false;          // a notice waits for the practice buttons
};
// The buttons, pressed this step (left and right again while held), and the mouse on the 640x480 picture.
struct Keys {
  bool left = false, right = false, a = false, b = false, x = false, y = false, clip = false, train = false;
  bool mouse = false, down = false;           // the mouse is over the picture; its button is held
  float mx = 0, my = 0;
};
enum class Ask { None = 0, Line, Clip, Train, Close };   // Train, Close: it is dark or shut by now; do it
// How the match is to be played.
struct Order {
  bool paused = false, follow = true;         // follow: where the players are; else on from `to` as it was played
  int32_t to = kFirst;
  uint32_t n = 0;              // a new number: go to `to` (follow: to the players)
};

class Show {
 public:
  enum State { Off = 0, Opening, On, Shutting };
  void open();
  static Show still(int waited) { Show s; s.state_ = On; s.waited_ = waited; return s; }   // the wait alone, as it stands
  Ask step(const Keys& k, const Sees& s);     // once per 60th
  void shut();                 // as B does
  void fade_out(Ask then);     // to black, then `then` (a notice's Go now, Training)
  bool on() const { return state_ != Off; }
  State state() const { return state_; }
  const Order& order() const { return order_; }

  // For the drawing.
  float opened() const;        // 0-1: how far the window is open (the lobby behind is as dark)
  float height() const;        // of its screen
  bool playing() const { return match_ != 0; }
  bool shows() const { return match_ != 0 && lock_ >= kLock && off_ == 0; }    // the match, whole
  bool usable() const { return state_ == On && fade_ == 0 && shows(); }
  bool waits() const { return state_ == On && match_ == 0; }
  int tune() const { return tune_; }          // frames since it was switched on
  int lock() const { return lock_; }          // since the match was found
  int off() const { return off_; }            // since it was switched off; 0: it isn't
  int dark() const { return dark_; }          // the wait's words going before a match (1 to kDark); 0 no
  int waited() const { return waited_; }      // frames the wait has been shown
  int victory() const { return vic_; }        // frames the victory has been shown; 0: it isn't
  float victory_seen() const { return 1 - ease((float)vic_out_ / kVictoryOut); }
  int before() const { return base_; }        // frames of the victory before this wait (its rows are there already)
  int time() const { return t_; }
  float bar() const { return ease((float)bar_ / 8); }                         // the timeline
  bool bar_open() const { return bar_on_; }
  bool dragging() const { return drag_; }
  int32_t now() const { return now_; }        // where the timeline is
  int32_t live() const { return live_; }
  bool behind() const { return now_ < live_ - kBehind; }
  bool paused() const { return order_.paused; }
  const std::vector<int32_t>& clips() const { return clips_; }
  int saved() const { return saved_; }        // frames left of the clip's notice (110 to 0)
  int32_t hover() const { return hover_; }    // the frame under the mouse on the timeline; INT32_MIN none
  float black() const;         // the fade over everything
  float x_of(int32_t frame) const;
  int32_t frame_at(float x) const;

 private:
  void go(int32_t frame);
  void to_live();
  State state_ = Off;
  int t_ = 0, tune_ = 0, lock_ = 0, off_ = 0, dark_ = 0, waited_ = 0, late_ = 0, shut_after_ = 0, vic_ = 0, vic_out_ = 0, base_ = 0;
  uint32_t match_ = 0, seen_ = 0;             // shown now; the last one there was (not again)
  bool over_ = false;                         // switching off because the match ended
  int32_t now_ = kFirst, live_ = kFirst;
  bool jumped_ = false;                       // the match isn't yet where the timeline is
  bool bar_on_ = false, drag_ = false, was_down_ = false;
  int bar_ = 0, still_ = 0;
  float mx_ = -1, my_ = -1;
  int32_t hover_ = INT32_MIN;
  std::vector<int32_t> clips_;
  int saved_ = 0, fade_ = 0;
  Ask then_ = Ask::None;
  Order order_;
};

// The room as the wait shows it. Numbers are the room rules' own (lobby_state.h Rules).
struct Room {
  std::string name, won;       // won: "Ann wins", after a match
  int phase = 0, special = 0, mode = 1, goals = 0 /* Smashketball, Soccer: to win */, hold = 0 /* King of the Hill: seconds to */, stocks = 4, minutes = 8, set = 0, stage_select = 0, game = 0;
  bool lost = false;           // cut off from the match, which goes on
  bool teams = false, on_results = false;     // on_results: the match that was watched, its players still on its results
  int strikes = -1;            // stages the striking side has still to strike; -1 nobody strikes
  struct Port { std::string name; int port = 0, character = -1, costume = 0, color = -1, team = 0; bool ready = false, me = false; };
  std::vector<Port> ports;     // those taken
  // The watched match's end: its own players (the room's ports may be others' by now), each side together.
  struct Finish {
    uint32_t n = 0;            // a new one: a new number; 0 none (or nobody won)
    std::vector<Port> ports;
    std::vector<uint8_t> won;  // for each of them
    int left = 0, game = 0;    // how many stand on the left
    bool teams = false;
  } finish;
  struct Waiting { std::string name; int character = -1, costume = 0; bool me = false; };
  std::vector<Waiting> line;
  // Ironman: everyone's line of fighters. A hidden one (or one not known here) is shorter than its count.
  struct Iron {
    bool on = false, loser = false;           // loser: the loser goes on to their next fighter, else the winner
    int count = 0;                            // fighters each
    struct Row { bool in = false, out = false, quit = false; std::vector<int> line; int count = 0, at = 0; };
    Row row[6];                               // by the room's ports; in: this run is theirs
  } iron;
  // Stadium: how the contest goes (mu_host.h MU_CONTEST_NEWS_*), once a PC in it has told.
  struct Contest {
    bool on = false, vote = false;
    int state = 0, who = -1, round = 0, rounds = 0, tries = 1;   // who: a port
    std::string event;
    struct Row { Port who; int points = 0, rank = 1; std::string score; };
    std::vector<Row> rows;                    // the most points first
  } contest;
  int watching = 0;
  bool in_line = false;
  // Y: the room's line for one without a port; a port of theirs is played on or sat out. Fixed: nothing to change.
  enum Seat { InLine = 0, SitsOut, Plays, Fixed } seat = InLine;
  std::string note;            // in place of the status, for a moment (solo practice's window)
};
std::string contest_title(const Room::Contest& c);       // the event, or what is done before the next
std::string status(const Room& r);            // what the room is doing, without its dots
// Solo practice's window (lobby_practice.h): whether this player is ready in the room, may say so, and its one line, which
// is the status and the button in turns (t: 60ths).
bool is_ready(const Room& r);
bool can_ready(const Room& r);
std::string line(const Room& r, int t);

// A stock lost, on the timeline.
struct Death { int32_t frame = 0; int character = 0, costume = 0; };

}  // namespace launcher::spectate
