// A tournament's rules with nothing drawn and nothing sent: who plays whom in every format, and the settings and lists the
// lobby carries for it (docs/lobby-tournament-mode-2026-12-23.md). Used by the lobby's owner (lobby_tour.cpp), and by every
// game's screens to draw the bracket (app/launcher/lobby_tour_*.inc). Entrants are numbers in seed order, 0 the first seed.
//
// A bracket is made from its options and the results in the order they came, so only those travel: every game works out the
// same matches from them. Putting a result back is leaving it out and making the bracket again.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace online::lobby::tour {

constexpr int kEntrantsMax = 64;                                    // as vanilla's Tournament
inline constexpr int kTops[12] = {0, 64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2};   // where the longer sets can begin; 0: none
enum Format { Single = 0, Double, RoundRobin, Swiss, Pools };

// The tournament's settings (Lobby settings' Mode). set, longer: 0 Single game, Best of 3, Best of 5, First to 3, 5, 10.
struct Settings {
  int format = Double;
  bool reset = true;            // the final again when the winners' side loses it
  bool third = true;            // a match for third place (one bracket)
  int rounds = 0;               // Swiss: 3-7, 0 by itself
  bool twice = false;           // Round robin: everyone meets twice
  int pool = 4, advance = 2;    // Pools: players in one, and how many go on
  bool after_single = false;    // the bracket after them: single, else double elimination
  bool by_entering = false;     // those who enter play, else everyone here
  bool by_hand = false;         // seeding by hand, else drawn at the start
  int fill = 0;                 // Phillips up to this many entrants (0, 4, 8, 16, 32, 64)
  int set = 1, from = 2, longer = 2;   // longer sets once `from` players are left (kTops)
  int at_once = 0;              // matches at once, 0 all
  int show_up = 3;              // minutes to come to a match, 0 no limit
  bool free_rooms = true;       // other rooms may be made during it
  bool play_ai = false;         // Phillip against Phillip: played on a PC here, else decided at once
  bool operator==(const Settings& o) const;
};
bool settings_ok(const Settings& s);
int minimum(const Settings& s);                 // entrants it needs
inline bool knocks_out(const Settings& s) { return s.format == Single || s.format == Double || s.format == Pools; }

// Somebody in the tournament. A player: id is theirs, and their character is looked up in the lobby. A Phillip: "ai:7".
struct Entrant {
  std::string id, name;
  bool sits = false;            // on the list, not playing
  bool ai = false, fill = false;   // fill: there to fill the bracket
  int character = -1, costume = 0;
  std::string preset;           // a Phillip's (phillip_models.h Preset::id)
};
// A match with a room: who stands by at its doors, and once both do, who has won how many games.
struct Call {
  int match = 0, room = 0;
  bool stood[2] = {false, false};
  int left = -1;                // seconds left to show up, as this state was sent; -1: no clock runs
  bool playing = false;         // both went in
  int games[2] = {0, 0};
};

inline bool ai_id(const std::string& id) { return id.compare(0, 3, "ai:") == 0; }

struct Source { enum Kind { None = 0, Seed, Winner, Loser, Again } kind = None; int of = -1, side = 0; };
struct Match {
  int id = 0;
  char bracket = 'W';           // W winners (or the only one), L losers, F grand final, R the final again, T third place, P round
  int round = 0, no = 0, group = -1;
  Source from[2];
  int who[2] = {-1, -1};
  int win = -1;                 // the side that won
  int games[2] = {0, 0};
  bool bye = false, off = false;       // off: the final again, not needed
  bool walkover = false, drawn = false;   // somebody left; two Phillips, decided at once
  bool ready() const { return !off && !bye && win < 0 && who[0] >= 0 && who[1] >= 0; }
  bool has(int e) const { return e >= 0 && (who[0] == e || who[1] == e); }
};
struct Result { int match = -1; int side = 0; int games[2] = {0, 0}; bool drawn = false; };   // match -1: entrant `side` left

class Bracket {
 public:
  static std::shared_ptr<const Bracket> make(int entrants, const Settings& s, const std::vector<Result>& log);
  // The same as `was` with a longer log, else made new.
  static std::shared_ptr<const Bracket> follow(const std::shared_ptr<const Bracket>& was, int entrants, const Settings& s, const std::vector<Result>& log);
  Bracket(int entrants, const Settings& s);
  bool report(int match, int side, int g0, int g1, bool drawn = false);
  bool leave(int entrant);
  bool may_undo(int match) const;
  std::vector<int> after(int match) const;      // the matches its result carried on into
  std::vector<Result> without(int match) const;   // the log with that result and those after it put back

  struct Row { int who = 0, won = 0, lost = 0, games_won = 0, games_lost = 0, against = 0, level = 0; };
  std::vector<Row> table(int group) const;      // standings of a pool (-1: everyone)
  std::vector<std::pair<int, int>> places() const;   // {entrant, place}, so far while it is played
  int champion() const;                         // -1 while it is played
  // How many players are left when this match is played (its round is "top 8"); 0 in pools, round robins and Swiss.
  int top(const Match& m) const;
  int set_of(const Match& m) const;             // Settings::set or longer
  std::string round_name(const Match& m) const;
  bool out(int e) const { return e >= 0 && e < n && out_[(size_t)e]; }
  bool is_double() const { return losers >= 0; }

  int n = 0;
  Settings set;
  std::vector<Match> all;
  std::vector<Result> log;
  std::vector<std::vector<int>> pools;
  std::vector<int> through;                     // who went on from the pools, by their new seed
  int winners = 0, losers = -1;                 // rounds on each side; -1: no losers' side
  int last = -1, again = -1, third = -1;        // the final, the final again, third place
  int rounds = 0;                               // Swiss and round robin
  bool over = false;

 private:
  Source add(char b, int round, const Source& x, const Source& y, int group = -1);
  void eliminate(const std::vector<int>& list, bool two_sides);
  void robin(const std::vector<int>& list, int group, bool twice);
  bool swiss();
  bool met(int a, int b) const;
  std::vector<int> apart(const std::vector<int>& list, int groups) const;
  void settle();
  void number();
  std::vector<char> out_;
  int made_ = 0, open_ = 0;
  size_t numbered_ = 0;
  bool bracket_made_ = false;
};
int games_to_win(int set);                      // 1, 2, 3, 3, 5, 10
std::string log_text(const std::vector<Result>& log);   // four letters each
bool log_from(const std::string& s, std::vector<Result>* out);
double strength(const std::string& preset);     // how likely a Phillip wins against another: his part of both

}  // namespace online::lobby::tour
