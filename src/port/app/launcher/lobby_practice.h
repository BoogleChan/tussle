// Solo practice while waiting in a lobby (docs/solo-practice-2026-12-21.md): what the practice buttons open, kept on this
// PC, and the notice that calls the player back. No game, network or drawing code here (tests/launcher_menu/
// practice_test.cpp): the lobby's screens (lobby_screen.cpp) choose and show it, the Native engine's host
// (source_host.cpp) starts Training CE and runs the notice over it.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace launcher::practice {

// Characters are the game's external ids (0-25: Captain Falcon ... Ganondorf), as the lobby's.
inline constexpr int kPickOpponent = -1;   // the player picks who the event is against
inline constexpr int kNoOpponent = -2;     // nobody is there
struct Event {
  int page;             // TM-CE's page: 0 Minigames, 1 General Tech, 2 Character-specific Tech
  const char* name;
  int opponent;         // kPickOpponent, kNoOpponent, or the character it brings
  bool stage;           // the player picks the stage (else it has its own)
  uint32_t players;     // who may play it, a bit per character; 0 anyone (Zelda's bit: Sheik too)
  uint32_t opponents;   // who it can be against, the same way
  const char* text;
};
// TM-CE's events (src/sourceport/game/training_ce/src/events.c), a page's in its own order: General Tech,
// Character-specific Tech, Minigames, as the list shows them.
inline constexpr int kEvents = 28;
const Event& event(int index);
int event_place(int index);              // its number on its page (TM-CE's eventID)
int event_index(const std::string& name);   // -1 none
int event_at(int page, int place);       // -1 none
inline constexpr int kEventList = -1;    // Settings::event: Training CE's own event list, each time

struct Fighter { int character = -1, costume = 0; std::string name; };   // name: the last opponent's player

enum class Opponent { Choose = 0, Last = 1, Set = 2 };
struct Settings {
  uint16_t buttons = 0x10;               // PAD bits, all held at once: Z
  int event = 0;                         // kEvents index (Training Lab), or kEventList
  Opponent opponent = Opponent::Last;
  Fighter set{2, 0, {}};                 // Opponent::Set's
  Fighter last;                          // the last opponent in a lobby match; character -1: nobody yet
};
// lobby_practice.json beside settings.ini. A bad or missing file, or bad values in it, give the defaults.
std::string to_json(const Settings& s);
Settings from_json(const std::string& text);
std::string path_beside(const std::string& settings_path);
Settings load(const std::string& settings_path);
bool save(const std::string& settings_path, const Settings& s);

// ---- the buttons
inline constexpr uint16_t kButtons = 0x1F7F;   // every PAD button bit
inline constexpr int kMaxButtons = 3;
std::string buttons_name(uint16_t buttons);    // "Z", "L+Z", "Z+D-Up"
int button_count(uint16_t buttons);
bool buttons_ok(uint16_t buttons);             // one to three, with Z, L or R (the menus use the others by themselves)

// The practice buttons on one controller: step() is true on the frame the last of them goes down with the others held.
struct Combo {
  uint16_t last = 0xFFFF;                // what was held (everything at first: buttons already down don't count)
  bool step(uint16_t held, uint16_t buttons) {
    const bool now = (held & buttons) == buttons && buttons != 0, was = (last & buttons) == buttons;
    last = held;
    return now && !was;
  }
};
// The room's buttons while practising (the user, 2026-12-26): L+R+A ready, L+R+B not ready, L+R+Y the window big and small.
// They begin the same as L+R+A+START (which leaves the event) and L+R+A+D-Down (the in-game menu): A and B count when they
// are let go or after a quarter of a second, and not if another button joined.
struct RoomKeys {
  enum Press { None = 0, Ready, NotReady, Zoom };
  // What is on in Training CE that uses A, B or Y itself (mu_practice.c).
  enum Busy { Menu = 1, Editor = 2, Still = 4 /* frame advance */, Camera = 8 /* the C-stick, for its free camera */ };
  static constexpr uint16_t kLR = 0x60, kA = 0x100, kB = 0x200, kY = 0x800;
  static constexpr int kWait = 15;
  uint16_t last = 0xFFFF, pend = 0;      // the one that was down with L and R (at first: anything held doesn't count)
  int t = 0;
  bool spoiled = false;
  void reset() { *this = RoomKeys(); }
  // Once a frame of the game. own: the player's own combinations (practice, menu, clip), which win when they are the same.
  Press step(uint16_t held, int busy, const uint16_t* own, int owns);
};
// The Buttons row asking for new ones: hold them, let go, and they are set. step() once per 60th.
struct Listen {
  enum Result { Waiting = 0, Done, Nothing, NeedsTrigger };
  bool on = false;
  uint16_t got = 0;                      // held together so far (shown in the row's box)
  int quiet = 0, left = 300;             // frames since everything was let go; until it gives up (5 s)
  bool ready = false;                    // what was down when it opened (the A that did) has been let go
  void start() { *this = Listen(); on = true; }
  Result step(uint16_t held);            // Done: `got` is good
};

// ---- who and what comes before the event
bool can_play(const Event* e, int character);
struct Rival {
  enum Kind { Pick = 0, Nobody, Known } kind = Pick;
  int character = -1, costume = 0;
  std::string why;                       // under the picture: "always", "last fought: Bob"...
};
Rival rival(const Settings& s, const Event* e);   // e null: the event list

// ---- the notice (over the game while the player practises)
// The lobby as this player's notice sees it, each frame.
struct LobbySees {
  bool open = false;                     // the lobby is still there
  int room = -1;                         // the player's room; -1 none
  std::string room_name;
  bool playing = false;                  // they hold a playing port in it with somebody to play against, and aren't ready
  bool start = false;                    // the room has gone to its stage select or match with them in it: they go at once
  Fighter opponent;                      // against whom (character -1: not picked yet)
  int line = 0;                          // their place among those waiting in it: 1 next; 0 not in line
  std::string invite, invite_name;       // an invitation to a group: from whom (id, name)
  Fighter invite_face;
  std::string invite_event;              // into this Training CE event; empty: their group
  std::string join;                      // their group is going into this room, and they have no port in it yet
  bool port = false;                     // they hold a port in it (playing or sitting out)
  bool match = false;                    // the room's match is on, without them
  bool set = false;                      // a set is under way (Room Rules): its games aren't the end of it
  std::string mate;                      // the member of their group on their team, while they hold a port
  bool mate_in = false;                  // a member of their group holds a port in the room
  int tour = -1, tour_left = -1;         // their tournament match is called and they aren't there: which, and the seconds
  Fighter tour_face;                     // left to show up (-1: no clock); against whom
  bool select = false;                   // the window can show the room between its matches (who plays, who is ready)
  bool keys = false;                     // the room's buttons work: in an event's match
  bool window = false;                   // the spectate window is up (lobby_spectate.h): it says itself how a match ended
};
// The room's match as the window shows it (launcher_host.cpp practice_live).
struct LiveSees {
  bool ready = false;                    // its picture can be drawn
  bool over = false;                     // and has reached the game's end
  std::string names, won;                // "Ann vs Bob"; once over, "Bob wins"
};
struct Notice {
  // Over: the room's match ended (its picture did, or the room left it) and their own hasn't come: they may go back, in
  // line or not (the user, 2026-12-23). Out: they aren't
  // in the room. In a room an invitation only offers (going to it leaves the room); in the lobby it calls.
  enum Kind { None = 0, Turn, Invite, Line, Over, Out } kind = None;
  std::string title, say;                // say: two lines, split at its line break or near the middle
  int face = -1, costume = 0;
  bool calls = false;                    // it counts down and takes the player there (else only news)
  bool offers = false;                   // the buttons take the player there, and it goes away by itself (Over)
  int count = 0;                         // frames left of the 10 seconds
  int news = 0;                          // frames left of news
  int open = 0;                          // 0-kOpen, the window's opening (and closing)
  bool closing = false;
};
// The window at the top right (the user, 2026-12-21): the room's match in small, which turns into the notice and back.
struct Window {
  static constexpr int kMove = 10, kLater = 8, kAll = kMove + kLater, kFade = 10, kLabel = 12;
  int in = 0;                            // 0-kAll: Training CE's parts make room (the first kMove), the window kLater after them
  int note = 0;                          // 0-kFade: from the match to the notice
  std::string label, old;                // its tab's words, and the ones before them
  int turn = kLabel;                     // 0-kLabel: from old to label
  Notice shown;                          // the notice in it (kept while it slides out)
  // Between the room's matches it shows the room: match, 0-kFade, from that to the match's picture. big: L+R+Y; zoom,
  // 0-kZoom, how far. say: a word in place of the room's line, for said frames more.
  static constexpr int kZoom = 10, kSaid = 150;
  int match = kFade, zoom = 0, said = 0, t = 0;
  bool big = false, keys = false;
  std::string say;
  float zoomed() const { return soft((float)zoom / kZoom); }
  static constexpr int kLinger = 20;
  int under = 0, linger = 0;             // 0-kFade: a fighter is behind it, and it lets more of the game through
  // Once per 60th. It stays see-through a moment after they leave, so that one at its edge doesn't make it flicker.
  void behind(bool fighter) {
    linger = fighter ? kLinger : linger > 0 ? linger - 1 : 0;
    under = std::min(std::max(under + (linger > 0 ? 1 : -1), 0), (int)kFade);
  }
  float seen() const { return soft((float)under / kFade); }
  static float soft(float u) { return u <= 0 ? 0.0f : u >= 1 ? 1.0f : u * u * (3 - 2 * u); }
  float room() const { return soft((float)in / kMove); }              // how far Training CE's parts have moved
  float slide() const { return soft((float)(in - kLater) / kMove); }  // how far in the window is
};
// Short news over a Training CE event played with others (the user, 2026-12-22: who changed its menu, and to what): the
// same window, one after the other, each gone by itself. The newest of one player takes the place of their last.
class News {
 public:
  void tell(const std::string& who, const std::string& say, int face = -1, int costume = 0);
  void step();                           // once per 60th
  const Window& window() const { return win_; }
  bool idle() const { return win_.in == 0 && list_.empty(); }
 private:
  static constexpr int kShow = 150, kMost = 4;
  std::vector<Notice> list_;             // the first is in the window
  Window win_;
  int left_ = 0;
};
class Caller {
 public:
  static constexpr int kOpen = 9, kCount = 600, kNews = 230, kHold = 45;
  enum Go { Stay = 0, Lobby, Room };     // Lobby: the lobby's page (an invitation opens there); Room: the room's select
  void reset() { *this = Caller(); }     // the player goes to practise
  // Once per 60th. held: every practice button is held.
  // under: a fighter is behind the window.
  Go step(const LobbySees& v, bool held, const LiveSees& live = LiveSees(), bool under = false);
  // The player leaves practice by themselves: where to (the room they are in, or their match; else the lobby).
  Go leaving() const;
  const Notice& notice() const { return now_; }
  const Window& window() const { return win_; }
  void bigger();                         // L+R+Y: big, or small again. Not with a notice up or as the match ends
  // A word about the room: line while the window shows it, else as news over the match.
  void say(const std::string& line, const std::string& news);
  void answered();                       // they said what the notice asked (ready): it goes
  float hold() const { return (float)hold_ / kHold; }   // the Hold bar, 0-1
 private:
  static constexpr int kStarting = 600;  // a match without a picture: the room is shown this long
  static constexpr int kTip = 180;       // the tab's "L+R+Y: bigger": this long after the match came, for as long
  static constexpr int kWon = 80, kSettle = 20, kStream = 180;   // "Bob wins" stands; the room's changes after a match; the picture's lag
  void tell(Notice n);
  Go notices(const LobbySees& v, bool held, bool wait);
  void label(const std::string& s);
  static std::string over_words(int line);
  Notice now_, next_;
  Window win_;
  int ended_ = 1 << 20, over_ = 0;       // frames since the room's match ended, and since its picture did
  int dark_ = 0, watched_ = 0, bigs_ = 0;   // frames of a match without a picture; of its picture; left of "smaller"
  bool ending_ = false, selects_ = false;   // the match's picture has reached its end; the window shows the room
  LobbySees seen_;
  bool started_ = false, released_ = false, called_ = false;
  bool over_told_ = true;                // this match's end has been told (nothing to tell before one was seen)
  int hold_ = 0;
  std::string invite_seen_;
  bool hurried_ = false;                 // the last minute of their tournament match's clock has been told
};

}  // namespace launcher::practice
