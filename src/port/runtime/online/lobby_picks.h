// The lobby, module lobby_picks: Ironman's lines while their players pick them (Rules::iron_pick,
// docs/ironman-mode-2026-12-24.md). A line being picked is its player's own business: it lives here, on the PC it is picked on,
// where everyone at that PC sees it. It goes straight to the games of the player's teammates (Team Battle), and to the room's
// owner only once it is confirmed (START); everybody else learns how many have been picked. When the lines are dealt the room
// shows them as its settings say, and what this PC saw of them stays known to it.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "lobby_state.h"
#include <functional>
#include <map>

namespace online::lobby::picks {

enum Act { Add = 1, Undo = 2, Fill = 3, Done = 4 };   // Undo takes the confirmation back first, then the last fighter

using Send = std::function<void(const std::string& as, const json& fields)>;       // "ironLine" to the owner; as: a guest, or ""
using Tell = std::function<void(const std::string& machine, const json& fields)>;  // the note "ironPicks" to one game

class Picks {
 public:
  // Follows the room as the state has it: the lines of this PC's players there are, for this run.
  void follow(const Room* room, const std::string& me, bool owner_changed = false);
  // A player of this PC, by id. false: nothing changed (not theirs to pick, in the line already, full, nothing to take back).
  bool act(const std::string& who, int what, int character, const std::function<uint32_t()>& random);
  // What is new to the owner and to the teammates; again after a second when the room's state doesn't show it.
  void step(const Room* room, const std::string& me, uint64_t now, const Send& send, const Tell& tell);
  // A teammate's note.
  void got(const Room* room, const std::string& me, const std::string& from, const json& d);
  // The rows as this PC may see them (they come from the state with nobody's picks in them): a bit per dealt row whose whole
  // line this PC saw picked.
  unsigned show(const Room& room, const std::string& me, Iron* iron) const;

 private:
  struct Line {
    int run = 0;                    // Iron::serial
    std::vector<int> line;
    bool done = false;
    // This PC's own:
    int version = 1, sent = 0;      // changes made, and the one the owner was last told
    uint64_t at = 0, told_at = 0;
    std::map<std::string, int> told;   // a teammate's machine: the version it has
  };
  int room_ = -1, count_ = 0;
  bool picking_ = false;
  std::map<std::string, Line> mine_, theirs_;   // by player id
};

// Rows of the state with nothing of the picks in them: what a game shows of them before Picks::show (the owner's own too).
void hide(Iron* iron, bool hidden);

}  // namespace online::lobby::picks
