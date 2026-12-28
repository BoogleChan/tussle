// The lobby, module lobby_state: what a lobby is (players, rooms, seats, rules) and its JSON form.
//
// Design: docs/lobby-design-2026-12-18.md. One game, the lobby's owner, holds the state; everyone else sends
// requests (lobby_authority.h) and draws what comes back. Nothing here talks to the network or the game: the
// transport is YouGame's plain room messages (lobby_wire.h), so the lobby moves unchanged from Melee Unlocked's
// YouGame listing (used for testing) to our own.
//
// Open scope (the design's rule): seat counts, port counts and teams are numbers, never a fixed 4.
// Melee's values (characters, stages, rules) are the game's own numbering:
//   character: the external character id, 0-25 as on the CSS (kRandom: random, chosen at Start from the seed);
//   stage: the internal stage id (the game's grkind), as the stage select and the replay use;
//   rules: VS mode's Rules and Additional Rules screens (see Rules).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "lobby_bracket.h"

namespace online::lobby {

using json = nlohmann::json;

inline constexpr int kVersion = 1;
inline constexpr int kCharacters = 26;       // external ids 0-25
inline constexpr int kRandom = -2;           // a random character, drawn at Start
inline constexpr int kNone = -1;             // no character picked
inline constexpr int kCostumes = 6;
inline constexpr int kPortsMax = 6;          // Triples later; a room's ports are its own number up to this
inline constexpr int kTeams = 3;             // red, blue, green
inline constexpr int kPlayersMax = 64;       // a lobby's ceiling (several YouGame rooms carry a big lobby)
inline constexpr int kRoomsMax = 16;
inline constexpr size_t kNameMax = 24;       // bytes of UTF-8
inline constexpr size_t kPracticeMax = 32;   // Player::practice
inline constexpr size_t kUserMax = 40;       // Player::user
inline constexpr size_t kChatMax = 80;       // a chat line, bytes of UTF-8

// ---- what a player is doing (the CSS shows a busy player's port dimmed, with text) ----
enum class Status {
  Here = 0,          // in the lobby or the room, free
  GameSettings,      // in the game's own settings (Melee's Options, Rules)
  PortSettings,      // in our settings (the in-game menu)
  Loading,           // loading a scene
  InMatch,           // playing the room's match
  Away,              // the idle timer ran out (the room's owner may close the port)
  // The select's screens over the CSS (the mockup's port status window, 2026-12-19). GameSettings is the
  // rules screen.
  RoomRules,         // the rules screen's Room Rules rows
  GameMode,          // the Game mode window
  NameTag,           // vanilla's name tag list
  Phillip,           // the in-game menu's Phillip AI page (PortSettings: the rest of the menu); with Player::adjusts,
                     // the select's CPU TYPE window
  Profile,           // the profile maker over the select, for the port in Player::adjusts (its own or a guest's)
};
// How a port's door shows Status::Profile (MuLobbyPort::busy, whose own numbers go on from the first ten statuses).
inline constexpr int kBusyProfile = 17;
const char* status_name(Status s);
bool status_from(const std::string& s, Status* out);
// A status that blocks the room's Start (the design: in the game's settings or ours, or still loading).
// Away does not block: a player who left their PC would hold the room forever (the owner closes the port).
inline bool blocks_start(Status s) {
  return s == Status::GameSettings || s == Status::PortSettings || s == Status::Loading || s == Status::RoomRules ||
         s == Status::GameMode || s == Status::NameTag || s == Status::Phillip || s == Status::Profile;
}

// ---- players, guests and groups (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles") ----
// A guest plays on another controller of a player's PC (the user, 2026-12-20): a player of its own in the lobby, with
// the id `<host's id>/g<n>` (n 2-4, the controller it was added from is the PC's own business), sent through its host's
// connection. It goes wherever its host goes: out of a room or the lobby with them, into a room with their group.
inline constexpr int kGuestsMax = 3;         // guests on one PC (four controllers)
inline constexpr int kGroupMax = 4;          // players in a group: the most a room seats
inline constexpr int kNoColor = -1;          // a player without a player colour: the game's port colours
std::string guest_id(const std::string& host, int n);   // n 2..kGuestsMax+1
// The host of a guest id, or empty when the id is not a guest's.
std::string guest_host(const std::string& id);
inline bool is_guest(const std::string& id) { return !guest_host(id).empty(); }
// Costumes each character has on the select (external ids 0-25; vanilla's own counts).
int costumes_of(int character);
// The costumes players add to a fighter (cosmetics::kSlots of them) come after its own: a game without one shows neutral.
inline constexpr int kAddedCostumes = 16;

struct Player {
  std::string id;            // the YouGame connection (yg_rooms Seat::connection), or a guest's (guest_id): unique
  std::string name;
  std::string user;          // their YouGame username, for friend requests (docs/lobby-history-2026-12-26.md); empty: not sent, a guest
  int room = -1;             // the room this player is in, -1 in the lobby itself
  Status status = Status::Here;
  uint32_t joined = 0;       // join order: who takes over when the owner leaves
  // The player's card (their profile on their PC): one colour for their shield, port colour and the emblem behind
  // their percent (0xRRGGBB, kNoColor: the game's own), and the character and costume put on their port when they
  // take one (kNone: none). Sent by their game; every game draws the colour.
  int color = kNoColor;
  int character = kNone;
  int costume = 0;
  // Their group's leader (a player id); empty: they lead their own (alone, or with their guests). A guest's is its
  // host's, never stored (group_of).
  std::string group;
  // The Training CE event they practise while they wait, by its name; empty: none. Sent only when set, so that a game
  // without it reads the state as before.
  std::string practice;
  int adjusts = -1;          // with Status::Phillip: the port whose CPU TYPE window they have open; -1 none. With
                             // Status::Profile: the port whose profile is being chosen
};
// The menus that change what the room plays: the rules, the game mode, a CPU (the user, 2026-12-23). While someone in
// the room is in one, sitting out or not, nobody else can ready and nothing starts. Turning off the CPU somebody is
// adjusting ends its hold at once, so that nobody left in that window holds the room.
bool in_menus(const struct Room& r, const Player& p);
bool username_ok(const std::string& s);   // letters, digits, - _ . and no longer than kUserMax
// The group a player is in: its leader's id (a guest: its host's group).
std::string group_of(const struct Lobby& l, const std::string& id);
// Everyone in the group led by `leader`: the leader first, then by join order.
std::vector<std::string> group_members(const struct Lobby& l, const std::string& leader);

// An invitation to a group (the Group window's + Invite, the players list's A): `from` asks `to` into their group.
struct Invite { std::string from, to; };
// A group joining a room together (the user, 2026-12-20: they enter as a group and pick their ports together): each
// member picks a port with their own controller; once every member has one, they all go in. `ports`: each member's
// pick, -1 none yet (members in the order of group_members).
struct GroupJoin {
  std::string leader;
  int room = 0;
  std::vector<std::string> members;
  std::vector<int> ports;
};

// ---- VS mode's rules (Melee's Rules and Additional Rules screens) ----
enum class Mode { Time = 0, Stock = 1, Coin = 2, Bonus = 3 };
enum class Handicap { Off = 0, Auto = 1, On = 2 };
enum class Editors { Owner = 0, Anyone = 1 };   // who may change the room's rules (the user, 2026-12-18)
// The Game mode window (the select's mode button): VS mode's Melee, one of Special Melee's modes, or ours.
enum class Special { Melee = 0, Stamina, SuddenDeath, Giant, Tiny, Invisible, SingleButton, Lightning, SloMo, FixedCamera,
                     War /* a lost stock goes to an opponent (shim/mu_war.c) */,
                     Tennis /* a KO wins the point and starts the match again (shim/mu_tennis.c) */,
                     Tag /* "it" loses a stock when a hidden timer ends (shim/mu_tag.c) */,
                     Turbo /* a hit lets the move be cancelled into another (shim/mu_turbo.c) */,
                     Volleyball /* two sides and a ball, on a court of its own (shim/mu_volley.c) */,
                     Stadium /* a contest of the single-player modes, in turns (shim/mu_contest.c) */,
                     Ironman /* everyone has a line of fighters, and nobody picks (lobby_iron.cpp) */,
                     Smashketball /* two sides, two hoops and a ball: Smash Remix's (shim/mu_hoops.c) */,
                     Soccer /* the same with goals */,
                     KingOfTheHill /* a stretch of the floor, held the longest (shim/mu_hill.c) */,
                     RandomKnockback /* every move sends people at an angle drawn for the match (shim/mu_knockback.c) */,
                     Hazard /* Tennis's points, and who was knocked out puts a piece into the stage after each (shim/mu_hazard.c) */ };
inline constexpr int kSpecials = 22;
// These two are played to Rules::goals: the rules screen's Stocks row is Goals while one is chosen.
inline bool goals_mode(Special s) { return s == Special::Smashketball || s == Special::Soccer; }
// This one to Rules::hold: the row is Seconds.
inline bool hold_mode(Special s) { return s == Special::KingOfTheHill; }
// Volleyball's court stands in Dream Land N64's place: a room playing it has no stage to choose. Smashketball's and Soccer's too.
inline constexpr int kVolleyballStage = 28;
// Stadium's events have stages of their own; the room's match carries Battlefield, which nobody plays on.
inline constexpr int kStadiumStage = 31;
// The stage a game mode has for itself; -1: the room chooses.
inline int special_stage(Special s) {
  return s == Special::Volleyball || goals_mode(s) ? kVolleyballStage : s == Special::Stadium ? kStadiumStage : -1;
}
// The stages a game mode has no place in. Hazard Mode puts pieces where the stage is still: not Mute City, Rainbow Cruise,
// Poke Floats, Big Blue and Icicle Mountain, which go past.
inline bool stage_fits(Special s, int stage) {
  return s != Special::Hazard || !(stage == 10 || stage == 11 || stage == 23 || stage == 24 || stage == 25);
}
// Room Rules' Set row (the user, 2026-12-19): Off, Best of 3/5, First to 3/5/10.
enum class SetLength { Off = 0, BestOf3, BestOf5, FirstTo3, FirstTo5, FirstTo10 };
int set_target(SetLength s);   // games won to take the set; 0 when Off
// Room Rules' Who plays next: who keeps a port when a match (or a set) ends and players are waiting.
// WinnerStays: the losers leave. WinnerLeaves: the winners do. LeavesAfterWins: the losers, and a winner with
// rotation_wins in a row (first, when fewer wait than leave). OwnerStays: everyone but the room's owner. In Team Battle
// whole teams change (lobby_authority rotate).
enum class Rotation { WinnerStays = 0, WinnerLeaves, LeavesAfterWins, OwnerStays };
// Room Rules' Stage choice: Melee's stage select, the first pick wins (casual), or strike stages (sets).
enum class StageChoice { Pick = 0, Strike };
// Room Rules' First strike (with Strike): who strikes first; random when there is no winner or loser yet.
enum class FirstStrike { Random = 0, Loser, Winner };
// Room Rules' Salty runback (General Codes' A+B held at a match's end): off in sets only (the default), on, off.
enum class Runback { NotInSets = 0, On, Off };

// The tournament-legal stages, a new room's Random Stage Select list (the user, 2026-12-20: every stage was on):
// FoD, Pokemon Stadium, Yoshi's Story, Dream Land, Battlefield, Final Destination (Slippi's stage ids).
inline constexpr int kLegalStages[] = {2, 3, 8, 28, 31, 32};
// A Training CE event a room can play (docs/training-ce-multiplayer-2026-12-22.md, "Online"): TM-CE's page and its number
// there. The room's select is then the event's own (mn/mncharsel.c), and its match runs in Event Match.
struct EventKind {
  int page, event;
  const char* name;
  int ports;        // the players it takes
  int cpus;         // CPUs it takes (1: the fighter everyone practises on)
  int stage;        // its own stage, -1: chosen
  int least;        // fighters it starts with
};
inline int event_code(int page, int event) { return page * 100 + event; }
const EventKind* event_kind(int code);   // Rules::event; null: none that a room can play

struct Rules {
  Mode mode = Mode::Time;
  int time_minutes = 2;          // Time and Coin: 0 (none, vanilla's infinite) or 1-99; Stock: 0 (none) or 1-99 (Stock time limit)
  int stocks = 3;                // 1-99
  int goals = 10;                // 1-99: goals to win (goals_mode)
  int hold = 30;                 // 1-99: seconds on the hill to win (hold_mode)
  bool teams = false;            // Team Battle
  bool friendly_fire = false;    // Team Battle only
  Handicap handicap = Handicap::Off;
  int damage_ratio_tenths = 10;  // 5-20 (0.5 to 2.0)
  // Melee's Stage Selection: 0 Any, 1 Random, 2 Ordered, 3 Turns, 4 Loser's pick, and ours, 5 Strike (the user,
  // 2026-12-20: Room Rules' Stage choice moved here). The room follows each (lobby_authority begin_stage).
  int stage_select = 0;
  bool score_display = false;
  int self_destruct = -1;        // -1 or -2 points
  bool pause = true;
  int item_frequency = 3;        // -1 None, 0 Very Low ... 4 Very High (Melee's item switch screen)
  uint32_t items = 0xFFFFFFFFu;  // Melee's item switch, one bit per item
  std::vector<int> random_stages{std::begin(kLegalStages), std::end(kLegalStages)};   // Random Stage Select's list; empty: every stage
  Editors editors = Editors::Owner;      // Rules & mode by: the rules screen and the Game mode window
  Editors ports_by = Editors::Owner;     // Close ports by: CPU and Phillip ports that aren't the player's own
  int ports = 4;                 // 2..kPortsMax: the room's ports
  Special special = Special::Melee;
  SetLength set = SetLength::Off;
  Rotation rotation = Rotation::WinnerStays;
  int rotation_wins = 3;         // LeavesAfterWins: 2-9
  StageChoice stage_choice = StageChoice::Pick;
  FirstStrike first_strike = FirstStrike::Random;
  bool spectators = true;        // others may watch the room's match
  bool joining = true;           // Joining: Open (anyone in the lobby may join the room) or Closed; the owner's
  Runback runback = Runback::NotInSets;
  bool set_ps_starter = false;   // Room Rules' Set stages: Pokemon Stadium a starter, Final Destination a counterpick
  bool skip_results = false;     // Additional Rules' Skip results: a match goes straight back to the character select
  int event = -1;                // a Training CE event's room: event_code; -1: VS mode's
  // Ironman's own (docs/ironman-mode-2026-12-24.md): who goes on to their next fighter after a match, the fighters still to
  // come hidden, and how many each line has.
  bool iron_loser = false;       // the last place goes on (and is out after their last one); else the winner
  bool iron_hidden = false;
  int iron_count = 25;           // 1 to kIronFighters
  bool iron_pick = false;        // everyone picks their own line, instead of a random one
  // Whoever is alive at a match's end starts the next one with the stocks (a Stock match's) and the percent they had left.
  bool iron_keep_stocks = false, iron_keep_percent = false;
};
inline constexpr int kIronFighters = 25;     // the select's (Zelda and Sheik are one)
bool rules_valid(const Rules& r, std::string* why);
json rules_json(const Rules& r);
bool rules_from(const json& v, Rules* out, std::string* why);

// ---- a port in a room ----
// Out: the player sits out on their port (vanilla's tab at N/A, the door kept with their tag, 2026-12-19).
// A Cpu with a player is that player's own CPU (their tab pressed once from HMN, as vanilla).
enum class SeatKind { Closed = 0, Human = 1, Cpu = 2, Phillip = 3, Out = 4 };
// A port that plays in the match.
inline bool fights(SeatKind k) { return k == SeatKind::Human || k == SeatKind::Cpu || k == SeatKind::Phillip; }
struct Room;
// The room's match (phase StageSelect or Match) holds this player: a port of theirs fights in it (in Match, the frozen
// setup's) and they are not back on the select from it. Everyone else stays on the select meanwhile.
bool plays_now(const Room& r, const std::string& id);
// A player of the room's match the others set to stand by while still on its results: their port in the room sits out,
// and the room doesn't wait for them.
bool stood_by(const Room& r, const std::string& id);
// Still on the room's match's results: in its match and not back yet (or left there when the room went on).
bool on_results(const Room& r, const std::string& id);
struct Seat {
  SeatKind kind = SeatKind::Closed;
  std::string player;        // Human, Out: who sits here. Phillip: whose PC runs the AI. Cpu: whose CPU (or none)
  int character = kNone;     // kNone, kRandom or 0..25
  int costume = 0;           // 0..costumes_of-1, then the added ones
  int team = 0;              // 0..kTeams-1 (Team Battle)
  int cpu_level = 0;         // Cpu: 1-9
  int handicap = 0;          // 0 or 1-9 when Rules::handicap is On
  std::string tag;           // Human: the name tag they chose on the select, its bytes in hex (the game's text, up to
                             // 16 bytes); shown over their fighter in the match. Empty: none
  bool ready = false;        // Human: pressed Start on the select (the user, 2026-12-20: every playing human ready takes
                             // the room to the stage select). Any change to the seat, or to the room's rules, clears it.
  // Cpu: Phillip's AI plays it (the user, 2026-12-22). ai: what was chosen, as phillip_models takes it ("*" Auto, a
  // preset's id, a model's name; empty: Melee's CPU); like: whom it plays like; ai_by: the player who chose it. He runs
  // on the chooser's PC while they fight in the match, else on another fighter's (phillip_machine). ai_for, ai_pct: that
  // PC says how far his AI's download is (100: here, -1: it failed), good while ai_for is still phillip_key().
  std::string ai, like, ai_by, ai_for;
  int ai_pct = 0;
  int stocks = 0, percent = 0;   // a frozen setup's: Ironman's kept stocks (0: the rules') and percent to start with
};
inline bool is_phillip(const Seat& s) { return s.kind == SeatKind::Cpu && !s.ai.empty(); }
std::string machine_of(const std::string& id);              // the PC a player is on (its connection id): a guest's host's; Phillip's (phillip_id)
std::string phillip_id(const std::string& machine, int port);   // his id among a match's players
// The PC that runs a seat's Phillip in a match of these seats: its chooser's when one of that PC's players fights in it,
// else that of the first fighting human in port order (none: the chooser's). Every game works out the same one.
std::string phillip_machine(const std::vector<Seat>& seats, const Seat& s);
std::string phillip_key(const std::vector<Seat>& seats, const Seat& s);
int phillip_ready(const std::vector<Seat>& seats, const Seat& s);   // 0-100 (100: he can play), -1 his AI's download failed
bool phillip_text_ok(const std::string& ai, const std::string& like);   // printable ASCII, 64 and 23 characters at most
bool tag_hex_ok(const std::string& hex);   // even length, at most 32, hex digits only
bool seat_from(const json& v, Seat* out, std::string* why);
json seat_json(const Seat& s);

enum class Phase { Css = 0, StageSelect = 1, Match = 2 };

// The match everyone starts from, frozen by the owner at Start (the design: "Agreeing on the match").
struct Setup {
  std::string match_id;
  uint32_t seed = 0;         // the game's random seed and the draw for random characters
  int stage = -1;
  Rules rules;
  std::vector<Seat> seats;   // every port, closed ones included, random characters already drawn
};
json setup_json(const Setup& s);
bool setup_from(const json& v, Setup* out, std::string* why);

// Room Rules' Stage choice: Strike, on the stage select (docs/lobby-design-2026-12-18.md, "Built: striking").
// Two sides (two players, or two teams) take turns hiding stages from the list until one is left: the first side
// strikes one, then each strikes two (the last turn only what leaves one). That stage is the match's.
inline constexpr int kStarterStages[] = {2, 8, 28, 31, 32};   // FoD, Yoshi's Story, Dream Land, Battlefield, FD
struct Strike {
  bool on = false;
  std::vector<int> stages;      // still in (Slippi's stage ids)
  std::vector<int> sides[2];    // each side's ports
  int turn = 0;                 // the side striking now
  int left = 0;                 // strikes left in its turn
};
json strike_json(const Strike& s);
bool strike_from(const json& v, Strike* out, std::string* why);

// ---- sets (Room Rules' Set row; the user, 2026-12-20) ----
// Slippi's ranked game setup between the set's two players (slippi-ssbm-c Scenes/Ranked/GameSetup.c, as
// yougame_ranked_policy.h reads it): game 1 strikes 1-2-1 from the five starters, seat 0 first; later games the last
// game's winner bans (Best of 3: one stage, as Slippi; Best of 5: none, the standard ruleset; First to N: none) and the
// loser picks from all six, not a stage DSR bars them (their last win's stage; Best of 5: every stage they won on).
// The game draws it with Slippi's own screen, and checks every step again with the same model (mu_ranked_setup_model).
inline constexpr int kSetStarters[5] = {2, 28, 8, 32, 31};     // Slippi's order: FoD, Dream Land, Yoshi's, FD, BF
inline constexpr int kSetStartersPs[5] = {2, 28, 8, 3, 31};    // Set stages: Stadium a starter in FD's place
inline constexpr int kSetStages[6] = {2, 28, 8, 31, 32, 3};    // Slippi's counterpick list: every legal stage
enum class SetStepKind { Strike = 0, Stage = 1 };              // Strike: game 1's strikes and later games' ban
struct SetStep {
  int index = 0;      // Slippi's step number (game 1's strikes are 2-4: 0 and 1 are its colour steps, never used here)
  SetStepKind kind = SetStepKind::Strike;
  int seat = 0;       // the set's seat 0 or 1
  int count = 1;      // stages this step takes
};
struct SetPlay {
  std::string players[2];          // each side's first player (seat 0 strikes first in game 1); empty: no set under way
  // Each side's players: one each in a set of two players; with Team Battle on, everyone on that side's colour when
  // the set began (the user, 2026-12-20: two colours, any number a side, so 1 against 2 is a set). team: each side's
  // colour, -1 without Team Battle. Every one of a side's players strikes and bans for it.
  std::vector<std::string> members[2];
  int team[2] = {-1, -1};
  int wins[2] = {0, 0};
  int game = 1;                    // the game being set up or played, 1-based
  int prev_winner = -1;            // the seat that won the last game; -1 in game 1
  std::vector<int> won[2];         // each seat's stages won on, in order (DSR)
  std::vector<int> results;        // each game's winning seat (the screen's pips)
  std::vector<std::vector<int>> steps;   // this game's steps taken: Slippi's 5-byte step packets {step, 0, 0, a, b}
  bool on() const { return !players[0].empty(); }
  int seat_of(const std::string& id) const {
    if (id.empty()) return -1;
    for (int k = 0; k < 2; ++k) {
      if (players[k] == id) return k;
      for (const std::string& m : members[k]) if (m == id) return k;
    }
    return -1;
  }
  bool teams() const { return team[0] >= 0; }
};
int set_bans(SetLength s);                                    // the winner's bans after game 1
// Pure: a player in the room waits for its set to end (the user, 2026-12-20): a set is under way and they aren't one of
// its two players. They can't pick, change ports, ready or change the rules until it ends (its target reached, a set
// player no longer playing on their port, or one leaving the room).
struct Room;
bool set_waiting(const Room& r, const std::string& id);
// Pure: Salty runback is allowed in the room now (a set under way turns it off unless Salty runback is On).
inline bool runback_allowed(const Rules& r, bool set_on) {
  return r.runback == Runback::On || (r.runback == Runback::NotInSets && !set_on);
}
std::vector<SetStep> set_steps(const SetLength s, const SetPlay& p);   // the current game's steps, in order
std::vector<int> set_pool(const Rules& r, const SetPlay& p);   // the stages this game's steps choose from
uint64_t set_barred(const Rules& r, const SetPlay& p);         // DSR: stages the loser may not take (bit per stage)
// The next step's stage choices: still in (not taken by this game's earlier steps) and not barred.
std::vector<int> set_open(const Rules& r, const SetPlay& p);
json set_json(const SetPlay& p);
bool set_from(const json& v, SetPlay* out, std::string* why);

// A player asked to a port of a room (the user, 2026-12-22 an event's, 2026-12-23 any): their icon and name stand on it until they answer.
// no: they said no; the one who asked sees it, and their game takes it away ("unask").
struct Asked { std::string player, by; int port = 0; bool no = false; };

// ---- Ironman (Special::Ironman): the room's run (docs/ironman-mode-2026-12-24.md) ----
// Every port that plays has a row: its fighters in a random order, played from the first on. A row belongs to who holds the
// port ("": Melee's CPU of nobody's), and goes with them to another one.
struct IronRow {
  bool on = false;
  std::string who;           // Seat::player
  std::vector<int> line;     // external ids. Hidden lines: only as far as shown, but on the owner's game (count has the rest)
  int count = 0;             // fighters in the whole line
  int at = 0;                // the one whose turn it is; count: played through
  bool out = false;          // out of fighters (the loser goes on), or gave up the run
  bool quit = false;         // gave it up
  int stocks = 0;            // what their last match left them (Rules::iron_keep_*); 0: a fresh start's
  int percent = 0;
  // Rules::iron_pick, while the lines are picked (Iron::picking). The picks themselves stay with the PC they are made on and
  // its player's teammates' (lobby_picks.h); the owner's game gets a line once it is confirmed, and tells nobody.
  int picked = 0;            // how many they have so far
  bool done = false;         // confirmed
  bool lost = false;         // the owner's game only, one that took the lobby over: the hidden rest is not the picked one
  bool live() const { return on && !out; }
};
struct Iron {
  int serial = 0;            // counts the runs dealt in this room
  bool picking = false;      // Rules::iron_pick: until everyone in it has confirmed their line; no line is in the state
  bool started = false;      // a match of it counted, or someone gave up: whoever takes a port now waits for the next one
  std::vector<IronRow> rows; // per port; empty: none dealt
  int playing = -1;          // the run the room's match belongs to (its serial)
  // The last run's end, as SetEnd: serial counts them; win, lose: a bit per port; how: 0 a line played through, 1 the
  // others out of fighters, 2 somebody gave up (either way also when only CPUs were left), and the run it ended.
  int end_serial = 0, end_run = 0, end_how = 0;
  unsigned win = 0, lose = 0;
};
struct Room {
  int id = 0;
  std::string name;
  std::string owner;         // a player id: the room's owner (rules, kicking idle ports)
  Rules rules;
  std::vector<Seat> seats;   // rules.ports of them
  Phase phase = Phase::Css;
  int stage_turn = -1;       // reserved for striking (sets); -1 in casual rooms
  Setup setup;               // valid while phase == Match
  SetPlay set;               // the set under way (Room Rules' Set row); its players' wins, games, DSR, this game's steps
  std::string set_winner;    // who took the last set (shown until the next match starts)
  // The last set's end, for the select's moment (the user, 2026-12-20: lights, confetti, Success! and Failure on the
  // doors, the crowd's cheer): serial counts the room's ended sets (each game plays a serial once); win and lose are
  // each side's room ports as they were (a bit per port), wins each side's games, target the set's (Best of 3: 2).
  // The ports go at the next match's start, as set_winner does; the serial stays.
  struct SetEnd {
    int serial = 0;
    unsigned win = 0, lose = 0;
    int wins[2] = {0, 0};
    int target = 0;
  } set_end;
  Strike strike;             // phase StageSelect, Stage Selection Strike with two sides
  // Stage Selection on the room's stage select: the port whose player picks (Turns, Loser's pick; -1 anyone), the
  // stage the room chose (Random, Ordered; -1 none); the last port that picked by Turns and the last Ordered place
  // (both kept from match to match, moved on as a match is frozen).
  int pick_port = -1;
  int forced_stage = -1;
  int turn_port = -1;
  int ordered = -1;
  std::vector<std::string> last_winners;   // who won the room's last match (First strike: Winner or Loser)
  // Phase Match: the players whose games are back at the select from it. The room leaves the match once every human
  // in it is back (or gone), so no one starts the next match while another is still on the results screen.
  std::vector<std::string> back;
  // Players of the room's last match still on its results after the room left it (set to stand by there, the others
  // back): their door says IN RESULTS until their game comes back (matchEnd), and one playing again holds Start.
  std::vector<std::string> results;
  // Who plays next (Rules::rotation). line: the players waiting for a port, the next one first; a player in the room
  // without a port who isn't in it watches. runs: the last match's players still going, their wins and matches in a
  // row (a set counts as one). leaving: decided by the first report of a match, the ports given up (as many as wait
  // in line) once the room leaves it, the first to go first.
  struct Run { std::string id; int wins = 0, games = 0; };
  std::vector<std::string> line;
  std::vector<Run> runs;
  std::vector<std::string> passed;   // Team Battle: in line, and a group behind them went first once: not again
  std::vector<std::string> leaving;
  std::vector<Asked> asked;
  // A tournament's match (Lobby::tour): its bracket number, on ports 1 and 2, nobody else's to change. runner: the player
  // whose PC plays two Phillips against each other, in the room without a port.
  int match = -1;
  std::string runner;
  Iron iron;                 // game mode Ironman
};
// Ironman: a port that fights but not in the run: out of it, or taken since it began (the next one deals it in).
bool iron_sits(const Room& r, size_t port);
// The port plays in the room's next match.
inline bool seat_plays(const Room& r, size_t port) { return fights(r.seats[port].kind) && !iron_sits(r, port); }
// May the player give up the run now (their port in it, and somebody left to win it).
bool iron_can_forfeit(const Room& r, const std::string& id);
// The port of this room somebody holds, a tournament's Phillip too; -1 none.
int room_port(const Room& r, const std::string& id);
// A player's place in their room's line: 1 the next to play, 0 not in it.
int line_place(const Room& r, const std::string& id);

// The lobby's tournament (docs/lobby-tournament-mode-2026-12-23.md), there while Lobby::mode is "tournament". Before it
// starts, list is who is entered; from then on the entrants in seed order, and log what has been played (lobby_bracket.h).
struct Tournament {
  tour::Settings set;
  Rules rules;                   // its matches' (a preset's; the set, the ports and who may change them are its own)
  std::string rules_name;        // that preset's
  std::vector<tour::Entrant> list;
  std::vector<tour::Result> log;
  std::vector<tour::Call> calls;
  bool started = false;
  int serial = 0;                // counts the tournaments started here
  int next_ai = 1;
  Tournament() { rules.mode = Mode::Stock; rules.stocks = 4; rules.time_minutes = 8; rules.ports = 2; rules_name = "Standard"; }
  int entrant(const std::string& id) const { for (size_t i = 0; i < list.size(); ++i) if (list[i].id == id) return (int)i; return -1; }
  const tour::Call* call(int match) const { for (const tour::Call& c : calls) if (c.match == match) return &c; return nullptr; }
};
json tour_settings_json(const tour::Settings& s);
bool tour_settings_from(const json& v, tour::Settings* out);

constexpr size_t kMusicMax = 96;   // Lobby::music: a disc file's name, or "@" + a song file's SHA-256 + " " + its name (a player's own song)

struct Lobby {
  std::string code;
  std::string owner;         // a player id: holds this state and decides every request
  uint64_t rev = 0;          // bumped on every change the owner makes
  int max_players = 16;
  std::string mode = "casual";   // or "tournament"
  Tournament tour;
  bool tournament() const { return mode == "tournament"; }
  // The lobby's settings (Create lobby, Lobby settings; the owner changes them with "lobbySettings").
  std::string name;              // shown at the top of the lobby screen; empty: the code
  bool rooms_by_owner = false;   // only the lobby's owner makes rooms (else anyone)
  bool rules_by_anyone = false;  // a new room lets anyone in it change its rules (else its owner)
  bool chat = true;              // lobby chat
  std::string music;             // the song the lobby screen plays (a disc file, "menu3.hps"); empty: the game's own
  bool file_sync = false;        // the players' cosmetics reach the room's other games: a room's owner's stage skin and songs
                                 // for everyone (docs/room-file-sync-2026-12-22.md). Off: fighters' skins only, as before
  std::vector<Player> players;
  std::vector<Room> rooms;
  std::vector<Invite> invites;
  std::vector<GroupJoin> joins;
  uint32_t next_join = 0, next_room = 1;

  const Player* player(const std::string& id) const;
  Player* player(const std::string& id);
  const Room* room(int id) const;
  Room* room(int id);
  // The port a player holds in their room, -1 when none (sitting out, or not in a room).
  int port_of(const std::string& id) const;
};

json lobby_json(const Lobby& l);
bool lobby_from(const json& v, Lobby* out, std::string* why);

// Who holds the lobby once `leaving` goes: the earliest-joined player left. Every game works it out the same
// way from the same state, so no election is needed. Empty: nobody left.
std::string next_owner(const Lobby& l, const std::string& leaving);

// Why the room's Start can't be pressed, or empty when it can (the design's CSS blockers that the state
// can see; the connection, build and ISO checks come from the transport).
std::string start_blocker(const Lobby& l, const Room& r);

}  // namespace online::lobby
