// The lobby, module lobby_service: this game's lobby, run on its own thread, for the game's screens.
//
// The game's select and stage select (the Native engine's, through the host API's lobby_* calls) read a
// View of the room this player is in and send what the player does as requests. Behind it a Session
// (lobby_session.h) talks to the lobby's other games over a YouGame room (lobby_yg.h).
//
// A lobby is opened from Online > Lobby (the Native engine's online menu: Create lobby, Enter code; host API
// lobby_menu), or from the environment for tests: MELEE_LOBBY=create makes one (its code goes to the log),
// MELEE_LOBBY=<code> joins one; MELEE_LOBBY_SEATS=N asks YouGame for a room of N seats (default 4). Until the
// room screens exist the player goes into a room on their own: the lobby's creator makes one, everyone else
// joins the first room there is.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "lobby_state.h"

namespace online::lobby::service {

struct PortView {
  int kind = 0;            // SeatKind
  int character = kNone;
  int costume = 0, team = 0, cpu_level = 0, handicap = 0;
  int stocks = 0, percent = 0;   // Ironman, in the match: what they start with (Seat::stocks: 0 the rules')
  bool mine = false;       // this game's player holds it (their port or their Phillip)
  int busy = 0;            // the holder's Status (0 Here)
  std::string name;        // Human, Out, a player's own CPU: the player's name
  std::string tag;         // Human: the name tag they chose (its bytes); empty: none
  std::string id;          // Human, Out, a player's own CPU: the player's id (the owner's player window)
  std::string practice;    // Human, Out: the event they are away practising alone (Player::practice); empty: none
  bool ready = false;      // Human: ready (Start pressed on the select; the small Ready over their door)
  // The holder's player colour (0xRRGGBB, kNoColor: none): their door, name tag, hand, shield and the emblem behind
  // their percent (lobby_state Player::color).
  int color = kNoColor;
  // A player of this PC holds it: 0 its own player, 2-4 a guest (by its number); -1 another PC's. controller: the
  // controller it plays with (0-3; -1 not known: the main player's is the first one plugged in that no guest has).
  int local = -1;
  int controller = -1;
  // Phillip plays it (Seat::ai): the choice, whom he plays like, whether this PC's player chose it, how far his AI is
  // (phillip_ready). A match between PCs shows him as a human (kind) whose pads one PC sends: local is kPhillipHere on
  // that PC, as a guest's number would be.
  std::string ai, like;
  bool ai_mine = false;
  bool ai_may = false;     // this PC's player may say who plays this CPU (the room decides: lobby_authority "phillip")
  int ai_pct = 0;
  // A free port someone was asked to: 1 waiting for their answer, 2 they said no.
  int asked = 0;
  std::string asked_name, asked_id;
  int asked_character = kNone, asked_costume = 0, asked_color = kNoColor;
  std::string adjuster;    // a CPU: another player who has its CPU TYPE window open; empty: nobody
};
// The room's ports in the order the netplay counts a match's players (match_players): its humans, then its Phillips.
std::vector<int> net_ports(const std::vector<PortView>& ports);
inline constexpr int kPhillipHere = kGuestsMax + 2;

struct RoomSeat { std::string id, name; int character = kNone, costume = 0; };
struct MatchPort { std::string id, name; int color = kNoColor; bool plays = false; };

// How the room's Stadium contest goes (mu_host.h MuContestNews has what each field means), as a PC in it told: the others
// have no other way to know, only its matches are recorded.
struct Contest {
  bool on = false;
  int state = 0, who = -1, round = 0, rounds = 0, tries = 1;
  bool vote = false;
  std::string event;
  struct Row { int character = -1, costume = 0, points = 0; std::string score, name; int color = kNoColor; };   // character -1: nobody
  Row row[4];   // by the room's ports; name and color are the lobby's
};
json contest_json(const Contest& c);
bool contest_from(const json& d, Contest& out);   // another game's: false when it isn't one

struct View {
  bool in_room = false;    // this game's player is in a lobby room (the select is the room's)
  uint64_t rev = 0;
  int room = 0;
  int local_port = -1;     // -1: sitting out
  int hand_port = -1;      // the port whose hand the player moves: local_port, or the first closed one (to take)
  int own_port = -1;       // the player's port in any form (playing, their own CPU, sitting out)
  int ports = 0;
  int phase = 0;           // Phase
  bool teams = false;
  Rules rules;             // the room's rules (VS mode's, Room Rules')
  bool may_edit = false;   // this player may change them (the room's owner, or anyone when Rules & mode by: Anyone)
  bool is_owner = false;   // this player owns the room
  std::string room_name;
  // Striking (phase 1, Room Rules' Stage choice: Strike, two sides): the stages still in (bit = Slippi's stage id),
  // whether it is this player's side's turn, its strikes left and a port on the striking side (its name).
  bool strike = false, strike_mine = false;
  uint64_t strike_stages = 0;
  int strike_left = 0, strike_port = -1;
  int strike_local_port = -1;   // the striking side's port played on this PC (its player's or a guest's); -1 none
  // The striking side's cursor (the shared cursor), for the others: its place on the stage select in thousandths of
  // the select's units; strike_cursor false while none has come (or none for 3 s), and for the striker.
  bool strike_cursor = false;
  int strike_cx = 0, strike_cy = 0;
  // Stage Selection on the room's stage select: the port whose player picks (Turns, Loser's pick; -1 anyone) and
  // whether that is this player; the stage the room chose (Random, Ordered; -1 none). The picker's cursor is shared
  // as the striker's is (strike_cursor, strike_cx, strike_cy).
  int pick_port = -1;
  bool pick_mine = false;
  int forced_stage = -1;
  // A set under way (Room Rules' Set row; lobby_state SetPlay): its game setup on Slippi's ranked screen.
  bool set_on = false;
  bool set_wait = false;          // this player waits for the room's set to end (lobby_state set_waiting)
  bool runback = true;            // Salty runback is allowed now (Room Rules' Salty runback; off in a set by default)
  bool skip_results = false;      // Skip results: the room's match's (as it was frozen), else the room's rule
  int set_seat = -1;              // this player's seat in it (0 strikes first in game 1); -1: not one of its players
                                  // (else a seat this PC's guest holds: their set is played on this screen too)
  int set_local_port[2] = {-1, -1};   // each seat's room port played on this PC (this player's or a guest's); -1 none
  int set_port[2] = {-1, -1};     // each seat's room port
  int set_game = 0, set_prev = -1, set_bans = 0, set_target = 0;
  int set_wins[2] = {0, 0};
  unsigned set_mask[2] = {0, 0};  // each side's room ports (a bit per port): its members' (teams), else its player's
  uint64_t set_barred = 0;        // DSR: a bit per stage the loser may not take
  // The room's last set's end (Room::SetEnd), for the select's moment: its serial (0: none yet), the winning and
  // losing sides' ports (0 once the next match starts), each side's games won (winner's first), the set's target.
  int set_end_serial = 0;
  unsigned set_end_mask[2] = {0, 0};
  int set_end_wins[2] = {0, 0};
  int set_end_target = 0;
  int set_starters[5] = {}, set_stages[6] = {};
  // Game mode Ironman: the room's run and its last one's end (Room::iron). A hidden line goes only as far as it has been
  // played, on the owner's game too. iron_forfeit: a bit per port played on this PC whose player may give the run up.
  bool iron_on = false;
  Iron iron;
  unsigned iron_forfeit = 0;
  // Rules::iron_pick. While the lines are picked (Iron::picking) a row's line has the fighters this PC may see: its own players'
  // and their teammates'; IronRow::picked says how many there are. iron_mine: a bit per port whose player picks on this PC;
  // iron_known: per port whose whole line this PC saw picked, which stays shown with the lines hidden.
  unsigned iron_mine = 0, iron_known = 0;
  std::vector<int> set_results;   // each game's winning seat
  std::vector<std::vector<int>> set_steps;   // this game's steps taken (Slippi's 5-byte step packets)
  std::string blocker;     // why Start can't be pressed; empty when it can
  bool menus = false;      // somebody else in the room is changing the match (in_menus): Start is refused
  int stage = -1;          // phase Match: the frozen setup's
  uint32_t seed = 0;
  std::string match_id;
  std::vector<MatchPort> recorded;   // phase Match: who plays, by the match's own ports (as its recording has them); id empty: a CPU. The room's
                                     // own seats (`port`) may change meanwhile for those who don't play it.
  bool playing = false;    // the room's match holds this player or a guest of theirs (plays_now): the select follows it
  int match_port = -1;     // phase Match: the port of this PC's first human in it (match_ticket's local player); -1 none
  int owner_port = -1;     // the room owner's port (the crown under their tag); -1: none
  std::string owner_machine;   // the room owner's game (machine_of), in a port or not
  bool file_sync = false;      // the lobby's File sync: the room owner's stage skin (and songs) are everyone's
  std::vector<RoomSeat> seats;   // an event's room: who holds its ports as it is now, while its match plays too
  int event = -1;          // the Training CE event the room plays (Rules::event); -1: VS mode
  std::vector<PortView> port;   // phase Match: the setup's seats for its players; else the room's
  // phase Match: the match's connection. 0: none (one human: the match is played on this PC alone),
  // 1: finding the players' addresses, 2: the ticket went to the game's netplay, 3: failed (net_error).
  int net = 0;
  std::string net_error;
  // net 2, while the games connect (the window on the stage select): link_try, the try the slowest of the match's PCs
  // is on (1 on the first; the window opens from 2); link, per entry of `port`: 0 not a player of the match, 1 this
  // PC's or connected, 2 still being reached. link_from: 1 this PC's own connections, 2 what the other PCs told.
  int link_try = 0, link_from = 0;
  std::vector<int> link;
  // The match was called off from that window: by whom (their name; empty: this PC's player), and a count that goes
  // up with each call.
  std::string off_by;
  uint32_t off_serial = 0;
  // The relay (lobby_relay.h), for PCs this one cannot reach. relay_can: it can be offered (every PC not reached is
  // on a build that has it). relay_say: this PC's own answer for the match (0 none, 1 yes, 2 no). relay_ask: a player
  // not reached who says yes and waits for this PC's answer (their name). relay_no: one who said no. relay_port: per
  // other PC, in the netplay's order, its stand-in's port on this PC once both said yes (0: none).
  bool relay_can = false;
  int relay_say = 0;
  std::string relay_ask, relay_no;
  std::vector<int> relay_port;
  Contest contest;         // phase Match, game mode Stadium: once it is known
};

// The match's connection (lobby match link). Every human player's game finds its UDP address (STUN and the
// LAN address, net_connect.h), tells the others through the lobby's room ("addr" notes), and once it has
// everyone's builds the ticket Slippi's netplay starts from (slippi_net.h MatchSearchSettings::ticket):
// the humans in port order on ports 1..n (CPUs and Phillip are not in online matches yet), the first one
// the decider. Every game builds the same ticket but for its own isLocalPlayer.
// Guests play on their host's PC (lobby_state guest_host): one connection carries every player of a PC. In the ticket
// each PC's first human (in port order) is its player; the others name it ("partnerOf": its port), and the netplay
// sends their pads with it.
struct Addr { std::string lan, ext, name; };
std::vector<std::string> match_players(const Setup& s);   // pure: the humans, in port order
std::vector<std::string> match_machines(const Setup& s);  // pure: the PCs the humans play on (connection ids), in port order of their first human
// Pure: the ticket for the PC `me` (a connection id); addrs by connection id. Null when an address is missing or no
// player of `me` plays.
json match_ticket(const Setup& s, const std::string& me, const std::map<std::string, Addr>& addrs);

// What the game's netplay starts from (handed over once per match, on the game thread).
struct MatchStart {
  std::string match_id;
  std::string ticket;     // get-ticket-resp JSON text
  uint16_t port = 0;      // the UDP port the addresses were found on
  bool teams = false;
  int character = 0, costume = 0, team = 0, stage = 0;
  uint32_t seed = 0;
  // This PC's guests: each one's netplay port (0-based, the ticket's port - 1) and pick.
  struct Guest { int net = 0; int character = 0, costume = 0, team = 0; };
  std::vector<Guest> guests;
};
bool take_match(MatchStart& out);

// Pure: what a player sees of the lobby state (for tests and the service).
View view_of(const Lobby& l, const std::string& me);

// The rules a room is made with (the lobby screen's New room window, the user 2026-12-20): Rules' game mode (Special),
// mode, stocks, time, Team Battle, ports, stage selection, set; everything else Rules' defaults.
struct NewRoomRules {
  std::string name;              // empty: "Room N"
  int special = 0, mode = 1, stocks = 4, minutes = 8, goals = 10, hold = 30;
  int handicap = 0, damage_tenths = 10, stage_select = 0;
  std::vector<int> random_stages{std::begin(kLegalStages), std::end(kLegalStages)};   // empty: every stage
  bool teams = false, skip_results = false;
  int ports = 4, ports_by = 0, set = 0, rotation = 0, rotation_wins = 3, stage_choice = 0, first_strike = 0;
  bool spectators = true, joining = true, set_ps_starter = false;
  int runback = 0;
};
Rules rules_of(const NewRoomRules& chosen);   // each choice kept to what the lobby accepts; out of range: the default

// A tournament's settings as the screen sends them: rules, a preset's, with its name ("": the rules stay).
struct TourChoice {
  tour::Settings set;
  NewRoomRules rules;
  std::string rules_name;
};
// The lobby's tournament for its screen, worked out once per state.
struct TourView {
  Tournament t;
  std::shared_ptr<const tour::Bracket> b;   // once started
  uint64_t rev = 0, at = 0;      // the state's, and when it came (Screen::now's clock): a call's seconds run from there
  int left(const tour::Call& c, uint64_t now) const { return c.left < 0 ? -1 : std::max(0, c.left - (int)((now - at) / 1000)); }
};
std::shared_ptr<const TourView> tour_view(const Lobby& l, const std::shared_ptr<const TourView>& was, uint64_t now_ms);

// A lobby's settings (the Create lobby screen, Lobby settings).
struct Settings {
  std::string name;              // empty: the lobby is shown by its code
  int max_players = 16;
  bool rooms_by_owner = false;
  bool rules_by_anyone = false;
  bool chat = true;
  std::string music;             // the lobby screen's song (a disc .hps); empty: the game's own
  bool file_sync = true;         // File sync (on in a new lobby): the room owner's stage skin and songs for everyone in a room
  bool tournament = false;       // the lobby's mode: free rooms, or a tournament
  std::shared_ptr<const TourChoice> tour;   // its settings, when they go with these
};

// Opens a lobby (what: "create", or a lobby code); nothing when one is open already. name: this player's
// YouGame name. settings: a created lobby's (sent as its first request). False when it did nothing (a
// lobby is open, or `what` is not a code).
// own_code: "create" opens the player's own lobby, whose code is always the same (lobby_history own_code); if it is up already they join it, and settings are not used. Empty: a code made at random.
bool start(const std::string& what, const std::string& name, int seats, const Settings* settings = nullptr,
           const std::string& own_code = {});

// Leaves the open lobby (its thread stops in the background).
void leave();

// The lobby as the online menu shows it.
enum class MenuState { None, Opening, Open, Stopped };
struct MenuStatus {
  MenuState state = MenuState::None;
  std::string code;        // Opening, Open: the lobby code
  int players = 0;         // Open
  bool in_room = false;    // Open: this player is in a room (Enter room goes to the select)
  bool put_out = false;    // Open: put out of their room by someone else (kicked), until they go back to the lobby
  std::string message;     // Stopped: why
};
MenuStatus menu_status();

// ---- The lobby screen (the in-game menu's Lobby page, app/launcher/lobby_screen.h) ----
struct ScreenSeat {
  std::string name;              // the player's, or "CPU"
  int character = kNone, costume = 0, team = 0;
  bool me = false;
  std::string id;                // the player's; empty for a CPU and a free port
  int color = kNoColor;          // their profile's
  int port = -1;                 // its port in the room, -1 none
  int line = 0;                  // waiting for a port: their place in the room's line (1 the next); 0 not in it
  bool watching = false;         // in the room without a port and not in its line: a spectator
  bool there = true;             // someone is on it (ScreenRoom::seats: false while the port is free)
};
struct ScreenRoom {
  int id = 0;
  std::string name;
  int phase = 0;                 // Phase
  int match = -1;                // a tournament's match (its number in the bracket)
  int wins[2] = {0, 0};          // and its games so far, port 1's and port 2's
  Rules rules;
  int players = 0;               // in the room, playing or not
  std::vector<ScreenSeat> playing;   // phase Match: the match's seats with someone in them
  std::vector<ScreenSeat> waiting;   // everyone else in the room (their picked character, if any)
  bool open = false;             // a port is free to take (on the character select, or while its match plays)
  std::vector<int> ports;        // its ports' SeatKind (0 free): the joiner's port picker
  std::vector<ScreenSeat> seats; // every port, in order, as the room's select has them
  // The last match's end, for the screen's winner and loser: over once a game is back from it (the first report
  // scores it); winners: the ids that won (empty: not known, or a CPU).
  bool over = false;
  std::vector<std::string> winners;
  bool mine = false;             // this player is in it
};
struct ScreenPlayer {
  std::string id, name;
  bool guest = false;            // a guest of another player's PC (lobby_state guest_host)
  std::string group;             // their group's leader
  bool invited = false;          // this screen's player has invited them (waiting for their answer)
  // What this screen's player may do to them (lobby_authority's kick): 0 nothing, 1 send them out of
  // their room (this player owns it), 2 out of the lobby (this player owns the lobby).
  int kick = 0;
  int room = -1;                 // -1: in the lobby
  int status = 0;                // Status
  std::string practice;          // the Training CE event they practise (empty: none)
  std::string user;              // their YouGame username (empty: not known)
  int character = kNone, costume = 0;   // their profile's
  bool owner = false, me = false, playing = false;
  int port = -1;                 // their port in their room; -1 none
  int line = 0;                  // their place in its line, 1 the next to play; 0 not in it
};
struct ChatLine { std::string name, text; };
// This player's group, for the Group window: its members, leader first.
struct GroupMember {
  std::string id, name;
  bool leader = false, me = false;
  int local = -1;                // a player of this PC: 0 its own, 2-4 a guest; -1 online
  int controller = -1;           // local: the controller (0-3)
  int color = kNoColor, character = kNone, costume = 0;
  int room = -1;
};
struct GroupInvite { std::string from, name; int room = 0; std::string event; int port = -1; bool training = false; };   // room: into that room (event: the Training CE event it plays, or the room's name; the port kept)
//   // an invitation to this player (from: the group's leader)
// A group joining a room (each member picks a port): the room, and each member's pick (-1 none yet).
struct GroupJoinView {
  bool on = false;
  int room = 0;
  std::string room_name;
  std::vector<int> taken;        // the room's ports: 1 taken by someone else
  struct Pick { std::string id, name; int local = -1, controller = -1, port = -1; };
  std::vector<Pick> picks;
};
struct Screen {
  MenuState state = MenuState::None;
  std::string code, message;     // message: Stopped's reason
  bool owner = false;            // this player owns the lobby (Lobby settings)
  Settings settings;             // the lobby's, as its state says
  std::vector<ScreenPlayer> players;   // the owner first, then by join order
  std::vector<ScreenRoom> rooms;
  int my_room = -1;
  std::vector<ChatLine> chat;    // oldest first, the last kChatLines
  std::string refused;           // the last request the owner refused, and its number
  uint32_t refused_n = 0;
  uint64_t rev = 0;
  std::vector<GroupMember> group;          // this player's group (just them when alone)
  bool group_leader = true;                // they lead it (they invite)
  std::vector<GroupInvite> invites;        // invitations to them
  GroupJoinView join;                      // their group joining a room
  std::shared_ptr<const TourView> tour;    // the lobby is a tournament's
  uint64_t now = 0;
};
inline constexpr size_t kChatLines = 32;
// Pure: the screen of a lobby state, for `me` (tests and the service).
Screen screen_of(const Lobby& l, const std::string& me);
Screen screen();

// ---- the player's card, guests and groups (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles") ----
// The card of this PC's player (local 0) or a guest (local 2-4): colour (kNoColor: none), the character and costume
// put on their port (kNone: none), and a guest's name. Sent now and again whenever the lobby is opened.
struct Card { int color = kNoColor, character = kNone, costume = 0; std::string name; bool rumble = true; std::string tag; };   // rumble, tag: this PC's only, never sent
void set_card(int local, const Card& c);
// What the room's select is to put on the port of a player of this PC (0, 2-4): the preferred name tag (the save's
// bytes, empty: none) each time their profile goes on a port, and the character too when they changed profiles there
// (coming in, the room has seated them with it). serial goes up with each; 0: nothing yet.
struct Wear { uint8_t serial = 0; bool pick = false; int character = kNone, costume = 0; std::string tag; };
Wear wear(int local);
// A guest on `controller` (0-3, the PC's own): added to the lobby with its card; 0 when every guest number is in use.
// port: the one they chose on the room's select (-1: the first free one).
int add_guest(int controller, const Card& c, int port = -1);
void remove_guest(int controller);
int guest_controller(int n);              // the controller guest n plays with; -1 none
// The controller that pressed Online > Lobby (0-3), kept until the next press; -1 not known.
void set_driver(int controller);
int driver();
// This PC's player's controller, of those plugged in (`on`, bit n: controller n): lobby_driver.h; -1 none.
int main_controller(uint8_t on);
// The profile controller c (0-3) plays as lets it rumble: its guest's card, else this PC's player's. No lobby open: yes.
bool controller_rumbles(int c);
void invite(const std::string& player);   // into this player's group (its leader)
void answer_invite(const std::string& leader, bool yes, int room = 0);   // room: GroupInvite::room
// A Training CE event's room (docs/training-ce-multiplayer-2026-12-22.md, "Online"), made from the event's own select:
// this PC's player on `port`, the CPUs already there, the players asked. false: no lobby is open.
struct EventCpu { int port = 0, level = 9, character = kNone, costume = 0; };
struct EventAsk { std::string to; int port = 0; };
bool event_room(int event, int port, const std::vector<EventCpu>& cpus, const std::vector<EventAsk>& asks);
void ask(const std::string& player, int port);
void unask(int port);
void leave_group();
void group_port(int local, int port);     // the member's pick for their group's join (-1 takes it back)
void group_cancel();

void create_room(int port = -1, const NewRoomRules& chosen = NewRoomRules());   // port -1: port 1;            // a room with the default rules (Stock 4, 8 minutes, 4 ports); the player goes in
void join_room(int room, int port = -1);   // port -1: the first free one (none: sitting out); -2: spectate (no port)
void get_in_line(bool on);                // in the room without a port: into its line, or out of it (still watching)
void leave_room();
// The room's owner on the select, another player's name box (the player window): 0 kick them out of the room, 1 make
// them the room's leader. Their id from the view's port.
void port_action(int port, int action);
void kick(const std::string& player);     // the lobby's owner: out of the lobby; a room's owner: out of the room
void lobby_settings(const Settings& s);   // the owner's
// The tournament (lobby_tour.cpp has what each does and who may).
void tour_settings(const TourChoice& c);
void tour(const char* op);                // tourStart, tourMix, tourAll, tourNew
void tour_who(const char* op, const std::string& who);   // tourOut (a Phillip), tourDrop
void tour_enter(const std::string& who, bool on);
void tour_move(const std::string& who, int to);
void tour_phillip(const std::string& who, const std::string& preset, int character, int costume, int how_many);   // who "": new ones
void tour_stand(int match, bool on, const std::string& as);   // at the doors of their match; as: this PC's player or its guest
void tour_result(int match, int side);
void tour_undo(int match);
void say(const std::string& text);        // a chat line, to everyone in the lobby
// The screen sent the player into a room: once they are in it, the game goes to the room's select.
// enter_select() says so (the screen closes the menu); the game takes it once (take_go_select).
void enter_select();
bool take_go_select();
// Starts it from MELEE_LOBBY / MELEE_LOBBY_SEATS when set (called once the YouGame sign-in is checked).
void start_from_environment(const std::string& name);

View view();
void pick(int port, int character, int costume, int team, int handicap);
// The name tag the player chose on their port (the game's text bytes, up to 16); empty: none.
void name_tag(int port, const std::string& bytes);
void phillip(int port, const std::string& ai, const std::string& like);   // who plays a CPU's port: his AI, or "" for Melee's CPU
// How far the AI is that a Phillip run on this PC needs: 100 it can play now, 0-99 downloading, -1 failed. The host
// answers and starts the download itself (source_host.cpp); asked about four times a second on the lobby's thread. The fighters
// are external ids, foe -1 when there is none yet.
void set_phillip_host(int (*state)(const std::string& ai, int fighter, int foe));
void seat(int port, const std::string& action, int cpu_level);   // take, leave, close, cpu
void set_ready(bool on, int port = -1);   // Start on the select readies the port (-1: this player's); B takes it back
void stage_back();               // B on the stage select: the room back to the character select
// The match's connection as the game's netplay has it (NetplayClient::LinkProgress), each frame from the game's thread.
void link_report(int try_no, uint32_t connected, int pcs);
void match_off();                // B on the window of a match that has not connected: the room back to its select
// The relay for the match that is connecting: this PC's answer (0 none or taken back, 1 yes, 2 no).
void relay_answer(int say);
// The game's netplay has a lobby match (from its start until its connection is dropped): its relay stays open.
void net_alive(bool on);
void stage(int stage);          // kRandomStage for a random one
void strike(int stage);         // Room Rules' Stage choice: Strike
// A set's game setup (Slippi's screen): the step of the seat on room port `port` (this player's, or a guest's on
// their behalf).
void set_step(int index, const std::vector<int>& stages, int port);
// The striker's cursor on the stage select (thousandths of its units), each frame; sent to the others about 10 times
// a second while it moves, once a second while it doesn't.
void strike_cursor(int x, int y);
// The cursor notes' rules (lobby_service.cpp, tested offline): who may move the shared cursor, and whether to send.
bool cursor_from_striker(const Lobby& l, const std::string& me, const std::string& from, int room);
bool cursor_due(bool moved, uint64_t now_ms, uint64_t last_ms);
void teams(bool on);
// The select's Game mode window: the room's game mode (lobby_state Special) and Team Battle, as a change of the
// room's rules; the owner's game decides (only editors may).
void game_mode(int special, bool teams);
// The same with Ironman's own settings (Rules::iron_*).
void ironman(int special, bool teams, bool loser, bool hidden, int count, bool keep_stocks, bool keep_percent, bool pick);
// The line of the player on `port`, of this PC, while the lines are picked: what as picks::Act (lobby_picks.h).
void iron_pick(int port, int what, int character);
void forfeit(int port);   // Ironman: the player of this PC on `port` gives the run up
// The rules screen's rows (Melee's Custom Rules: mode, time, stocks, handicap, damage ratio, stage selection), as a
// change of the room's rules; the owner's game decides (only editors may).
void vs_rules(int mode, int time_minutes, int stocks, int handicap, int damage_tenths, int stage_select);
void skip_results(bool on);   // Additional Rules' Skip results
// Room Rules' rows (the room's own), as a change of the room's rules; owner-only rows are checked by the owner's game.
struct RoomRows { int ports, editors, ports_by, set, rotation, rotation_wins, stage_choice, first_strike; bool spectators, joining, set_ps = false; int runback = 0; };
void room_rules(const RoomRows& rows);
// The rules screen's Random Stage Select: the room's random list (stage ids; empty: every stage). Rules editors only.
void random_stages(const std::vector<int>& stages);
void rename_room(const std::string& name);   // the room's owner's (Room Rules' Room name)
// winners: the ports that won, one bit each (0: not known; the set's score then stays as it is).
// room_ports: the game played the match on the room's ports (MuLobbyView::net_map); else over the network the humans
// were ports 1..n in seat order and are mapped back.
// quit: the port of the player who ended the match with L+R+A+Start (-1: none), numbered as winners.
// last: the ports in last place, as winners (Ironman's Loser advances).
// match_kept, before it, Ironman: a port still alive at the match's end, numbered as winners, and what it had left.
void match_kept(int port, int stocks, int percent);
void match_end(const std::string& match_id, unsigned winners = 0, bool room_ports = false, int quit = -1, unsigned last = 0);
void status(Status s);
// The Training CE event this player practises while they wait ("": none), for everyone's players list.
void practising(const std::string& event);
// The idle mark: a free player (status Here) who has not touched a controller for kAwaySeconds is marked Away; a
// touch brings back the game's own status. `idle_seconds`: the time since the last controller change
// (host::input_idle_seconds); null: no idle mark.
inline constexpr double kAwaySeconds = 180;
void set_idle_clock(double (*idle_seconds)());
// The players' own skins between the room's games (lobby_skins.h; hle/cosmetics_host.cpp gives these). Lobby's thread.
struct SkinHooks {
  std::function<std::vector<std::string>(int character, int costume)> mine;   // a pick's skins, as text, its costume's first
  std::function<std::vector<std::string>()> all;                               // every fighter's skin in use on this PC: with File sync on they go to the whole lobby
  std::function<std::vector<std::string>()> room;                              // more of this PC's for the room, whatever is picked (may be empty): the owner's stage skins
  std::function<uint64_t()> generation;                                        // changes when `mine` or `room` may give something else
  std::function<bool()> want;                                                  // other players' skins are shown on this PC
  std::function<void(const std::string& machine, const std::vector<std::string>& texts)> got;   // empty: none (any more)
};
void set_skin_hooks(SkinHooks h);   // once, before the first lobby
// This PC watches the room's match and skins of its players are still on their way. Any thread.
bool skins_coming();
// The players' own files between the room's games (lobby_files.h; hle/cosmetics_host.cpp gives these). Lobby's thread.
// Only in a lobby whose File sync is on, and only on a PC that shows other players' skins (SkinHooks::want).
struct FileOwn { std::string path; uint8_t kind = 0; };   // lobby_files.h Kind
struct FileHooks {
  // This PC's files the lobby needs from it, as things are now: this player owns the room they are in or not (false
  // with no room), its stage (-1 none yet), and the lobby's own song when this player owns the lobby and Lobby music
  // is one of theirs (its file's SHA-256; "" otherwise).
  std::function<std::vector<FileOwn>(bool room_owner, int stage, const std::string& lobby_song)> mine;
  std::function<uint64_t()> generation;                    // changes when `mine` may give something else
  std::function<bool(uint8_t kind, const std::vector<uint8_t>& bytes)> check;   // a received file, by this PC's reader for its kind
  std::string cache;                                       // the folder what is received is kept in (UTF-8)
};
void set_file_hooks(FileHooks h);   // once, before the first lobby
// A file this PC has by its hash, its own or received: its path, "" when not (yet). Any thread.
std::string file_path(const std::string& hash);
// This PC's game in a room's contest: how it goes; on false: it has left. Any thread.
void tell_contest(const Contest& c);
// A file's SHA-256 by its path, as the transfer names it (worked out once a file); "" when it can't be read. Any thread.
std::string file_hash(const std::string& path);
// The song a File sync room plays (hle/stage_music.*): the room owner's game says which song its lists picked for the
// stage being loaded, and every other game of the room plays that one. kind: 0 the game's own choice, 1 the stage's
// main song, 2 its alternate, 3 a file (hash: its SHA-256; "" for 0 to 2).
// tell_song: any thread. Sent only when this player owns the room they are in and the lobby's File sync is on;
// otherwise dropped. The hook: once, before the first lobby; called on the lobby's thread for a note from the owner's
// game of the room this player is in, with File sync on (notes from anyone else are dropped).
void tell_song(int stage, bool held, int kind, const std::string& hash, const std::string& name = std::string());   // name: a file's song's name, for "Song name in a match" on the other games
// The lobby's music left to the game (Lobby music: the game's), in a File sync lobby: its owner's Lobby list pick is
// everyone's. tell_lobby_pick: this player's pick now, a song file's hash as file_hash gives it ("" none); any thread;
// sent and offered only while this player owns the lobby. lobby_song_said: the owner's, for another game to play
// (file_path has it once it arrived); "" when there is none, File sync is off, or this player owns the lobby.
void tell_lobby_pick(const std::string& hash);
// A player's victory song (their profile's): heard by everyone at the results of a room's match they win, in a lobby
// with File sync on. set_victory_song: one of this PC's players' (0 the player, 2-4 a guest), a song file's hash as
// file_hash gives it and its path ("" none); any thread. victory_song_path: the song file of the player on that port
// (0-3) of the room's last match, on this PC; "" when they have none, or it has not arrived here.
void set_victory_song(int local, const std::string& hash, const std::string& path);
std::string victory_song_path(int port);
std::string lobby_song_said();
void set_song_hook(std::function<void(int stage, bool held, int kind, const std::string& hash, const std::string& name)> got);

// Friend requests (yg_friends.h): this player's YouGame username, sent with their card; tells a player's game that they
// were asked, or that their request was accepted, so that it looks (friend_hook: this game was told).
void set_username(const std::string& user);
void tell_friend(const std::string& player);
void set_friend_hook(std::function<void()> told);
// The lobby this player came into, once its state is here, and again when its name changes (lobby_history.h). owner: as
// they came in. Not for one that this player made.
struct SeenLobby { std::string code, name, owner, owner_user; int character = kNone, costume = 0; };
void set_seen_hook(std::function<void(const SeenLobby&)> seen);
// How far a game of the room is with the room's files, 0 to 99; -1: it has them all, or there is nothing to get
// (File sync off). "" for this PC's own. For the select's SYNC bar under a name tag. Any thread.
int sync_percent(const std::string& machine);
// What the room's owner offers, as far as it has come: for the screen, and for whoever plays the files.
struct FileComing { std::string hash; uint8_t kind = 0; uint32_t size = 0, have = 0; };
std::vector<FileComing> files_coming();
std::vector<std::string> files_of(const std::string& machine);   // the hashes that game offers now
enum class IdleStep { None, Away, Back };
IdleStep idle_step(double idle_seconds, Status current);   // pure (tested offline)
// The status the game itself last sent (the select, the rules screen): kept, so that when our own menu closes over
// the game its status comes back (restore_status) instead of "here".
void game_status(Status s, int adjusts = -1);   // adjusts: the port whose CPU TYPE window is open (Status::Phillip)
void restore_status();

}  // namespace online::lobby::service
