// The YouGame lobby's screens in the in-game menu (its "lobby" page), in the look of Melee's Tournament
// mode: Main (Create lobby, Join lobby), Create lobby (its settings), Join lobby (the code) and the lobby
// itself (the code, rooms, players, chat). The design, agreed with the user from the mockup "Lobby screens
// mockup": docs/lobby-design-2026-12-18.md ("The lobby screens"). Drawn and run by Menu (lobby_screen.cpp);
// the lobby comes through LobbyAccess (launcher_host.cpp binds it to runtime/online/lobby_service.h), so the
// launcher does not depend on the online code and the offline menu check can feed it made-up lobbies.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "../../runtime/online/lobby_bracket.h"
#include "lobby_practice.h"
#include "lobby_presets.h"

namespace launcher {

namespace tour = online::lobby::tour;   // the tournament's rules: nothing drawn, nothing sent

// A tournament's settings as they are set. rules_name "": the matches' rules stay as they are.
struct LobbyTourChoice { tour::Settings set; NewRoomView rules; std::string rules_name = "Standard"; };
// The lobby's tournament (lobby_service::TourView, made plain).
struct LobbyTour {
  tour::Settings set;
  std::string rules_name;
  std::vector<tour::Entrant> list;             // who is entered; once started, in seed order
  std::vector<tour::Call> calls;
  bool started = false;
  int serial = 0;
  std::shared_ptr<const tour::Bracket> b;      // once started
  int entrant(const std::string& id) const { for (size_t i = 0; i < list.size(); ++i) if (list[i].id == id) return (int)i; return -1; }
  const tour::Call* call(int match) const { for (const tour::Call& c : calls) if (c.match == match) return &c; return nullptr; }
  bool going() const { return started && b && !b->over; }
};

struct LobbySettingsView {
  std::string name;              // empty: the lobby is shown by its code
  int max_players = 16;
  bool rooms_by_owner = false;   // only the owner makes rooms
  bool rules_by_anyone = false;  // anyone in a room may change its rules (else its owner)
  bool chat = true;
  std::string music;             // the song the lobby screen plays (a disc .hps, "menu3.hps"); empty: the game's own
  bool file_sync = true;         // File sync (on in a new lobby: the user, 2026-12-26): the room owner's stage skin and songs reach everyone in a room (Create's eighth row)
  bool tournament = false;       // Mode: free rooms, or a tournament
  std::shared_ptr<const LobbyTourChoice> tour;   // its settings, when they were set here
};

// What the screens show of the lobby (lobby_service::Screen, made plain).
struct LobbyView {
  enum State { None = 0, Opening = 1, Open = 2, Stopped = 3 };
  int state = None;
  std::string code, message;     // message: why it stopped
  bool owner = false;            // this player owns the lobby
  LobbySettingsView settings;
  struct Seat {
    std::string name; int character = -1, costume = 0, team = 0; bool me = false;
    std::string id;              // the player's; empty a CPU's, or a free port's
    int color = -1;              // their profile's colour (0xRRGGBB); -1 their port's
    int port = -1;               // its port in the room (0 on); -1 none (waiting)
    bool watching = false;       // no port and not in the line for one: a spectator
    bool there = true;           // someone is on it (a port's seat: false while it is free)
  };
  struct Room {
    int id = 0;
    std::string name;
    int phase = 0;               // 0 character select, 1 stage select, 2 match
    int mode = 1;                // 0 Time, 1 Stock, 2 Coin, 3 Bonus
    int stocks = 4, minutes = 8, ports = 4;
    int goals = 0;               // Smashketball and Soccer: goals to win; else 0
    int hold = 0;                // King of the Hill: seconds to win; else 0
    bool teams = false;
    int players = 0;             // in the room, playing or not
    std::vector<Seat> playing;   // phase 2: the match's
    std::vector<Seat> waiting;   // everyone else in the room
    bool open = false;           // a port is free on the character select
    std::vector<int> port_kinds; // its ports: 0 free, else taken (the port picker)
    std::vector<Seat> seats;     // every port of the room, in order, as its select has them now
    // The last match's end: over once a game is back from it, winners the ids that won it (none: not known).
    bool over = false;
    std::vector<std::string> winners;
    bool spectators = true;      // Room Rules' Spectators: Y may watch it without a port
    bool mine = false;
    int match = -1;              // a tournament's match, and its games so far
    int wins[2] = {0, 0};
  };
  // kick: 1 this player may send them out of their room, 2 out of the lobby (0: neither).
  struct Player {
    std::string id, name; int room = -1; int status = 0; bool owner = false, me = false, playing = false; int kick = 0;
    bool guest = false;          // another player's guest (on their PC)
    std::string group;           // their group's leader
    bool invited = false;        // this player invited them (waiting)
    std::string user;            // their YouGame username; empty: not known (a guest, an older game)
    std::string practice;        // the event they practise in Training CE ("Training CE": its event list); empty: none
    int character = -1, costume = 0;   // their profile's
  };
  std::vector<Player> players;   // the owner first
  std::vector<Room> rooms;
  int my_room = -1;
  struct Line { std::string name, text; };
  std::vector<Line> chat;        // oldest first
  std::string refused;           // the last refused request, and its number (a new number: show it)
  uint32_t refused_n = 0;
  bool signed_in = true;         // to YouGame (a lobby needs it)
  // This player's group (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles"): leader first.
  struct Member {
    std::string id, name;
    bool leader = false, me = false;
    int local = -1;              // this PC's: 0 its player, 2-4 a guest; -1 online
    int controller = -1;         // local: the controller (0-3)
    int color = -1, character = -1, costume = 0;
    int room = -1;
  };
  std::vector<Member> group;
  bool group_leader = true;
  struct Invite { std::string from, name; int room = 0; std::string event; int port = -1; bool training = false; };   // room: into that room (event: its name, or a Training CE event's: training)
  std::vector<Invite> invites;   // to this player
  // The group joining a room: each member's port (-1 none yet); taken: the room's ports others hold.
  struct Join {
    bool on = false;
    int room = 0;
    std::string room_name;
    std::vector<int> taken;
    struct Pick { std::string id, name; int local = -1, controller = -1, port = -1; };
    std::vector<Pick> picks;
  };
  Join join;
  std::shared_ptr<const LobbyTour> tour;   // the lobby is a tournament's
  int tour_age = 0;              // seconds since that state came: a call's time runs on
};

// A profile on this PC (runtime/online/lobby_profiles.h, made plain): a name, a player colour (0xRRGGBB, -1 none),
// the character and costume put on the player's port, whether the controller playing as it rumbles, and their name tag
// (the save's text bytes, name_tags.h; empty: none).
struct LobbyProfile { std::string name; int color = -1, character = -1, costume = 0; bool rumble = true; std::string tag;
                      std::string victory; };   // victory: the song heard when they win a room's match (a song's id; "" none)
struct LobbyProfiles {
  std::vector<LobbyProfile> list;
  int last[4] = {-1, -1, -1, -1};   // per controller: the profile last used
};

// The Join lobby page (docs/lobby-history-2026-12-26.md): the lobbies this player has been in, the open ones first, their
// YouGame friends and the requests either way, and the code of their own lobby.
struct LobbyHome {
  enum Link { Unknown = -1, Stranger = 0, Friends, Incoming, Requested };
  struct Past {
    std::string code, name, owner, when;       // when: "Yesterday", "Dec 18"
    int character = -1, costume = 0;           // the owner's
    int up = 0;                                // 1 open, -1 not open, 0 not known
    int players = -1, friends = 0;             // open: how many are in it (-1 not told), how many of them friends
  };
  struct Friend {
    std::string username, name;
    int link = Friends;
    bool online = false;
    std::string lobby, lobby_name;             // the code of the lobby they are in, and its name when it is in the history
    int character = -1, costume = 0;           // as last seen, when known
  };
  std::string own_code;                        // empty: not signed in
  std::vector<Past> past;
  std::vector<Friend> friends;                 // those whose request was declined here left out
  bool checked = false;                        // YouGame answered about the lobbies (or refused to)
  bool friends_known = false;
  std::string message;                         // why the friends couldn't be read
  bool said_ok = false, said_accept = false;   // what came of the last request sent or accepted, its number
  std::string said, said_to;
  uint32_t said_n = 0;
};

// Empty functions: no lobby page.
struct LobbyAccess {
  // The Join lobby page's data, and a lobby's friend requests: asked every frame of either (page: the first), which is
  // also what lets YouGame be asked again when it is time. friend_request: false while the last is on its way.
  std::function<std::shared_ptr<const LobbyHome>(bool page)> home;
  std::function<bool(const std::string& username, bool accept)> friend_request;
  std::function<void(const std::string& username)> friend_decline;   // kept on this PC: YouGame isn't told
  std::function<void(const std::string& player)> tell_friend;        // that player's game looks for the request or the answer
  std::function<void(const std::string& code)> forget_lobby;
  std::function<std::string()> new_code;                             // a new code for this player's own lobby
  std::function<LobbyView()> view;
  // Open a lobby: "" when it is opening, else why not (not signed in, one is open already...).
  std::function<std::string(const LobbySettingsView&)> create;
  std::function<std::string(const std::string& code)> join;
  std::function<void()> leave;
  // The tournament (runtime/online/lobby_tour.cpp has what each does and who may).
  std::function<void(const LobbyTourChoice&)> tour_settings;
  std::function<void(const char* op)> tour;                        // tourStart, tourMix, tourAll, tourNew
  std::function<void(const char* op, const std::string& who)> tour_who;   // tourOut (a Phillip), tourDrop
  std::function<void(const std::string& who, bool on)> tour_enter;
  std::function<void(const std::string& who, int to)> tour_move;
  std::function<void(const std::string& who, const std::string& preset, int character, int costume, int how_many)> tour_phillip;
  std::function<void(int match, bool on, const std::string& as)> tour_stand;
  std::function<void(int match, int side)> tour_result;
  std::function<void(int match)> tour_undo;
  std::function<void(int port, const NewRoomView& rules)> create_room;   // port -1: port 1
  std::function<presets::Store()> load_presets;                    // the New room window's, saved on this PC
  std::function<void(const presets::Store&)> save_presets;
  std::function<void(int room, int port)> join_room;   // port -1: the first free one
  std::function<void(const LobbySettingsView&)> change_settings;   // the owner's
  std::function<void(const std::string&)> rename_room;             // the player's room's owner's
  std::function<void(const std::string&)> say;
  std::function<void(const std::string& player)> kick;            // by the player's id (Player::id)
  std::function<void(const std::string&)> copy;                    // to the clipboard
  std::function<std::string()> paste;                              // from the clipboard
  std::function<void(int controller)> buzz;                        // a short rumble (0-3)
  std::function<std::vector<std::string>()> tags;                  // the save's name tags (name_tags.h), those just made too
  std::function<std::vector<std::pair<std::string, std::string>>()> songs;   // the player's songs (Cosmetics > Audio): id, name
  std::function<void(const std::string& tag)> new_tag;             // one made here, for the game to save
  std::function<int()> driver;                                     // the controller that opened the lobby (0-3; -1 not known)
  // The player is in their room: the game goes to VS mode's select once the menu closes.
  std::function<void()> enter_select;
  std::function<void()> enter_watching;   // before it: they came to spectate, in the window over the lobby (Y)
  // Profiles, guests, groups.
  std::function<LobbyProfiles()> profiles;                         // as saved on this PC
  std::function<void(const LobbyProfiles&)> save_profiles;
  std::function<void(int local, const LobbyProfile&)> set_card;    // 0 this PC's player, 2-4 a guest
  std::function<int(int controller, const LobbyProfile&)> add_guest;   // its number (2-4), 0 none free
  std::function<void(int controller)> remove_guest;
  std::function<void(const std::string& player)> invite;
  std::function<void(const std::string& leader, bool yes, int room)> answer_invite;
  std::function<void()> leave_group;
  std::function<void(int local, int port)> group_port;             // -1 takes the pick back
  std::function<void()> group_cancel;
  // The song to play while the lobby page shows (a disc .hps), or "" for the game's own: the host plays it and puts the
  // game's song back. Called every menu frame on the lobby page, and with "" when it leaves.
  std::function<void(const std::string& file)> music;
  // The player's own songs for Lobby music's list (Cosmetics > Audio's My songs): the value the lobby carries
  // ("@" + the file's SHA-256 + " " + its name) and the name. Empty function: only the disc's songs.
  std::function<std::vector<std::pair<std::string, std::string>>()> own_songs;
  // The player colour (0xRRGGBB) of the room's port as the match draws it (free for all, a human's); -1 the port's own.
  std::function<int(int port)> port_color;
  // Solo practice (lobby_practice.h). start: Training CE opens with what is saved, for the controller that asked, as the
  // profile given (null: none chosen); "" when it does (the menu closes), else why not.
  std::function<practice::Settings()> load_practice;
  std::function<void(const practice::Settings&)> save_practice;
  std::function<std::string(int controller, const LobbyProfile*)> start_practice;
};

// What a profile flow or a guest's picker reads: the menu's input (this PC's player, the keyboard too) or one
// controller's presses.
struct FlowKeys {
  bool up = false, down = false, left = false, right = false, a = false, b = false, x = false, y = false, start = false;
  bool fast = false;   // L or R held: big steps
  std::string typed;
  bool paste = false;
};

// The profile window and its steps, run by one controller (-1: this PC's player, every other input too).
struct ProfileFlow {
  enum Stage { Closed = 0, Window = 1, Editor = 2, Name = 3, Character = 4, Colour = 5, Ask = 6, Rumble = 7, Tag = 8, TagName = 9 };
  int stage = Closed;
  int controller = -1;           // the controller it belongs to; -1 the main player's (merged input)
  int local = 0;                 // 0 this PC's player, 2-4 a guest (0 for a new guest until it is added)
  bool by_host = false;          // a guest's, opened by this PC's player on their card: both controllers work it
  bool new_guest = false;        // a controller that isn't anyone's yet: a guest once a profile is chosen
  bool walking = false;          // a new profile: Name, Tag, Character, Colour, Rumble in turn
  int current = -1;              // the profile played as (index), -1 none
  int row = 0;                   // the window's cursor: 0 the current card, 1.. the others, last + New
  int editing = -1;              // the profile being edited (Editor and the steps), -1 a new one
  LobbyProfile draft;
  int edit_row = 0;
  int key_row = 0, key_col = 0;  // the name's keyboard
  int char_cursor = 0;           // the character grid's cursor
  int colour_row = 0;            // the colour step: 0 the palette, 1-3 R G B
  int palette = 0;
  int tag_row = 0;               // the Tag step: 0 No tag, the save's tags, Name Entry
  std::vector<std::string> tags; // the save's, as the step opened
  std::string tag_typed;         // Name Entry (TagName): what is typed
  int rumble_row = 0;            // the Rumble step: 0 On or Off, 1 Done
  std::vector<std::pair<std::string, std::string>> songs;   // the Editor's Victory song row: the player's songs (id, name)
  bool songs_read = false;
  long rumble_tk = -100;         // the frame (LobbyAnim::tk) rumble was last switched: its block is blank for two, as Melee's
  int ask_delete = -1;           // Y on a profile: delete it? (yes/no)
  bool ask_yes = false;
};

// The controllers of this PC's guests while no lobby is open, a bit each: their presses are theirs alone, not the
// menu's (launcher_host.cpp read_held; in a lobby it asks the lobby itself).
inline uint8_t g_lobby_home_guests = 0;

// The screens' motion, counted in the game's 60 frames a second (lobby_screen.cpp tick): Tournament mode's own counters
// (gmtou_0.c: the frame, the rows' pulse, the ring...), the windows opening, and each room's match.
struct LobbyAnim {
  enum Scene { None = -1, Main = 0, Create, Join, Keys, Lobby, Port, Practice, Entrants, Bracket, Champion, Home };
  double left = 0;               // the part of a frame not counted yet
  long tk = 0;                   // every frame
  int scene = None, page = 1;    // the page shown, and which of the frame's three shapes it has
  int bz = 0, bg = 0;            // the frame's own counter, the sphere's
  int t = 0, header = 0, tab = 0, win = 0, tray = 0, title = 0;   // since the page settled
  int pulse = 10, ring = 0, button = 10, box = 0, spin = 0;
  int arrow_l = 0, arrow_r = 0;  // a value's arrow, lit after a press
  int window = 0, window_t = 0;  // the window over the page, and how long it has been open
  uint32_t cursor = 0;           // what the cursor is on (it starts its pulse again when it moves)
  struct Door { int state = 0, f = 0; } door[6];
  struct Room {
    float centre = -1, playing = -1;               // eased to where the room is now
    std::vector<LobbyView::Seat> shown, next;      // the seats drawn, and those they are changing to
    float change = 1;                              // 0 to 1 through that change
    bool shown_play = false, next_play = false;
    std::string label, old_label;
    float label_t = 1;
    bool known = false, was_over = false, armed = false;
    std::vector<LobbyView::Seat> line;             // everyone else in the room, as drawn (it changes out of sight)
    std::vector<LobbyView::Seat> match;            // the match on now (or just over)
    std::vector<std::string> winners;              // its winners, until the result has been shown
    bool pending = false;
    int result = -1;                               // the result's frame, -1 none
    std::vector<uint8_t> won;                      // for each seat shown
  };
  std::map<int, Room> rooms;
  int connect = 0, connect_t = 0;                  // the Connecting window: the state drawn and its frame
  long connect_since = 0;
};

// Where the player stood on the lobby's page when they went to practise.
struct LobbyPlace { bool on = false; int area = 0, top = 0, room = 0, room_scroll = 0, player_row = 0, players_scroll = 0, group_col = 0, tour = 0; };

// Kept while the menu is closed for a match: which results were seen, and the way back to the bracket.
struct LobbyTourKept { std::string code; int serial = -1, called = -1; std::vector<char> seen; bool shown = false, back = false; };
// The tournament's pages (docs/lobby-tournament-mode-2026-12-23.md; lobby_tour_model.inc, _input.inc, _draw.inc).
struct LobbyTourUi {
  enum Page { Off = 0, Entrants, Bracket, Champion };
  int page = Off;
  // The windows over a page, the last on top.
  enum Win { NoWin = 0, Setup, Phillip, Characters, Entrant, Called, Places, Match };
  std::vector<int> windows;
  int win() const { return windows.empty() ? (int)NoWin : windows.back(); }
  // Setup: the settings being changed, and its row (kept to what is shown).
  LobbyTourChoice draft;
  bool rules_set = true;         // draft.rules is what it says (else only the name is known)
  int set_row = 1;
  // Add or Change a Phillip (phil.id empty: new ones), and those to add once the lobby is a tournament's.
  tour::Entrant phil, phil_was;
  int phil_n = 1, phil_row = 0, phil_grid = 0;
  struct Wanted { tour::Entrant e; int n; };
  std::vector<Wanted> pending;
  // Entrants: its buttons or its list; a player being moved (their place among those who play).
  bool on_list = false;
  int button = 0, row = 0, top = 0;
  std::string moving;
  int move_from = 0, move_to = 0;
  std::string who;               // the Entrant window's
  int who_row = 0;
  // The bracket: its page (winners, losers, pools...), the chosen match, a standings page's round and first row, whole or
  // close, and where the picture is.
  int view = 0, sel = -1, round = 0, table_top = 0;
  bool whole = false, cam = false;
  float cx = 0, cy = 0, cz = 1;
  int match = -1, match_row = 0, called_row = 0, places_top = 0;
  // The doors of a match (its number, -1 none): each door's frame, and how long both have been ready.
  int door = -1, door_f[2] = {0, 0}, door_both = 0;
  long quiet = 0;                // no call before this frame (LobbyAnim::tk)
  int over_t = 0;
  enum Question { NoQuestion = 0, AskStart, AskUndo, AskDrop };
  int ask = NoQuestion, ask_match = -1;
  std::string ask_words, ask_who;
  // When each match began and was decided, as this screen shows it (LobbyAnim::tk; kNever: not yet).
  static constexpr long kNever = -1000000000L, kLongAgo = -100000L;
  struct Times { long at = kNever, done = kNever; };
  std::vector<Times> times;
  int times_serial = -1;
  // Where everything on a bracket is: x in lines, a match's bar at the top of its row.
  struct Node { int match = 0; float x = 0, y = 0; struct Foot { float x = 0, y = 0; int from = -1; } foot[2]; bool top = false; };
  struct Layout { std::string key; std::vector<Node> nodes; std::vector<int> of; float w = 1, h = 72; };
  mutable Layout layout;
  std::map<std::string, std::pair<int, int>> faces;   // everyone seen here: those who left keep theirs
  using Kept = LobbyTourKept;
  static inline Kept kept;
};

// The screens' own state (Menu::lobby_).
struct LobbyUi {
  LobbyAnim anim;
  LobbyTourUi tour;
  // RoomName: only the keyboard, for the player's room's name, opened from the game's Room Rules (the menu's
  // "roomname" page); done or cancelled, the menu closes back to Room Rules.
  // Practice: the first page's Settings (what the practice buttons open).
  enum Screen { Decide = -1, Main = 0, Create = 1, Join = 2, InLobby = 3, RoomName = 4, Practice = 5, Home = 6 };   // Home: Join lobby
  int screen = Decide;
  bool editing = false;          // Create: changing the open lobby's settings (Lobby settings), not a new one
  bool copy_code = false;        // a lobby this player made: copy its code to the clipboard once it has one
  // The Connecting window, from Join or Create until the lobby answers (mockup boards 13-13d): 0 none, 1 connecting,
  // 2 connected, 3 refused (the lobby or YouGame answered no), 4 failed (no answer, or the line dropped).
  int connect = 0;
  double connect_at = 0;         // when its stage began
  bool connect_home = false;     // from the Join lobby page's lists (else a code typed on Join)
  bool connect_create = false;   // Create (else Join): where A goes after a refusal, what Try again repeats
  LobbySettingsView connect_settings;
  std::string connect_why;       // a refusal's or failure's reason
  int main_row = 0, create_row = 0;   // Main: 0 Create lobby, 1 Join lobby, 2 Settings, 3 the Group window. Create: 0-7 its rows, 8 OK, 9 Redo
  int create_top = 0;                 // Create: the first row in view (eight rows, seven fit)
  LobbySettingsView draft;
  std::string code;              // Join: the letters typed so far (six in all)
  int code_row = 0, code_col = 0;   // the letter grid's cursor; the row under it: Paste, Delete, Join
  // In the lobby: 0 the top buttons, 1 the rooms, 2 the players list.
  int area = 1, top = 0, room = 0, room_scroll = 0, players_scroll = 0;
  // The on-screen keyboard: for the lobby's name (1), a chat line (2) or the player's room's name (3).
  int keyboard = 0, key_row = 0, key_col = 0;
  std::string typing;
  // Going into a room: waits until the lobby says the player is in it (or any room, -1: one being made).
  bool entering = false;
  bool entering_to_watch = false;   // Y: to spectate it
  int enter_room = -1;
  int enter_since_room = -1;     // the room the player was in when they asked (a new room: any other)
  double enter_since = 0;
  // A yes/no question: Leave the lobby? (ask_kick empty), or Kick this player? (ask_kick: their id).
  bool asking = false, ask_yes = false;
  // The port picker when joining a room: which room, the port under the cursor.
  bool picking = false;
  int pick_room = -1, pick_port = 0;   // pick_room -1: a room being made (every port free)
  std::string ask_kick, ask_name;
  int ask_kind = 0;              // Player::kick of the one asked about
  // The players list's cursor (area 2): a row of the others (the owner's row is above them; not selectable), and how
  // many rows the list shows (draw_lobby's, to keep the cursor in view).
  int player_row = 0, players_shown = 6;
  // Quick chat: the D-pad (not the stick) sends a preset line on the lobby's screen. The D-pad bits held last frame,
  // and when the last line went (one every kQuickGap seconds).
  uint16_t dpad_held = 0;
  double quick_at = -100;
  // A note for a few seconds (Code copied, a refusal).
  std::string note;
  double note_until = 0;
  bool note_bad = false;
  uint32_t refused_seen = 0;
  bool refused_primed = false;
  double time = 0;
  LobbyView view;                // this frame's
  // Groups and profiles: the Group window's cursor (area 3), the players list's choice (Invite / Kick), the
  // profile flow, the store as loaded, and each controller's last held bits and repeat timers.
  int group_col = 0;
  bool player_menu = false;
  int player_menu_row = 0;
  std::string player_menu_id, player_menu_name;
  // Join lobby (lobby_home_input.inc): its data, the part the cursor is on and its place in each (kept on the same lobby
  // and friend while the lists change), its windows and questions, and the lobbies nobody answered in (when, by code).
  std::shared_ptr<const LobbyHome> home;
  enum HomeArea { AtButtons = 0, AtPast, AtFriends };
  int home_area = AtPast, home_button = 0, home_row = 0, home_top = 0, home_friend = 0, home_friend_top = 0;
  enum HomeWindow { NoHomeWin = 0, Mine, Answer };
  int home_win = NoHomeWin, home_win_row = 0;
  std::string home_code, home_user, home_name;
  enum HomeAsk { NoAsk = 0, AskForget, AskNewCode };
  int home_ask = NoAsk;
  std::string home_words;
  std::map<std::string, double> home_shut;
  uint32_t home_said = 0;
  bool home_said_primed = false;
  std::string friend_asked;      // the name of who was last asked, for the note
  static inline std::set<std::string> friends_seen;   // whose request was already told
  int player_menu_kick = 0;
  bool invite_window = false;    // the Group window's + Invite: its window (another controller's button, or a player)
  int invite_pick = 0;           // that window's cursor on its list of players
  ProfileFlow flow;
  LobbyProfiles store;
  bool store_loaded = false;
  bool own_card_sent = false;    // this PC's player's remembered profile went to the lobby
  uint16_t ctrl_last[4] = {};
  double ctrl_held_for[4][4] = {}, ctrl_next[4][4] = {};
  int invite_row = 0;            // the invitation popup: 0 Join, 1 Decline
  int join_cursor[5] = {};       // the group's port picker: each local player's cursor (0 its player, 2-4 guests)
  // The port picker with this PC's guests (the user, 2026-12-20: everyone on one window): each local player's cursor and
  // the port they took (-1 none; 0 this PC's player, 2-4 guests), then sent to the group's join once the room has it,
  // and when (to let them pick again by hand if the lobby refused it).
  int pick_cursor[5] = {}, local_pick[5] = {-1, -1, -1, -1, -1};
  // Create room's New room window (before the port picker): its rows' cursor and the rules chosen (kept for the next).
  bool room_rules = false;
  int room_rules_row = 0;
  // Its two tabs, and the frames since the tab changed. Presets: the cursor on preset_rows and the frames since it moved;
  // an own preset's Edit or Delete window; the editor (rules and row of its own; preset_at: the one edited, -1 a new one).
  enum RoomTab { TabPresets = 0, TabRules = 1 };
  int room_tab = TabPresets, room_tab_t = 100;
  presets::Store preset_store;
  bool presets_loaded = false;
  int preset_cur = 1, preset_t = 100;
  bool preset_menu = false, preset_edit = false;
  int preset_menu_row = 0, preset_at = -1, preset_row = 0;
  NewRoomView preset_draft;
  bool music_list = false;       // Lobby settings' Lobby music list (A on its row): the cursor's song
  int music_cur = 0;
  bool music_previewing = false;  // Y in the list plays music_preview ("" the game's) until the list closes
  std::string music_preview;
  bool room_stages = false;      // its Random stages list (A on that row): a stage's cursor
  int room_stage_cur = 0;
  NewRoomView room_draft;
  double pick_sent_at[5] = {-1, -1, -1, -1, -1};
  int remove_ask = -1;           // B on a guest's controller: remove that guest? (its controller)
  bool remove_yes = false;
  // This PC's guests while no lobby is open (the first page's Group window): each one's controller, their profile being
  // the one that controller last used. They go into the next lobby opened, and stay after leaving it.
  // Kept while the menu is closed too.
  static inline std::vector<int> home_guests;
  bool home_sent = false;        // they went to the lobby that is open
  int room_seen = -2;            // this player's room at the page's last frame; -2: not known (just back from a select)
  bool line_up = false;          // the port page of a room with no port free: A gets in its line
  // Solo practice: what is saved, the Settings page's cursor (Buttons, Opens, Opponent), the window open from it, and the
  // lobby page's place, kept while the player practises (the menu closes; this one is made again when they come back).
  practice::Settings prac;
  bool prac_loaded = false;
  bool other_skins = true;   // Settings' last row: other players' skins in the rooms (settings.ini other_skins)
  int prac_row = 0;
  enum PracticeWindow { NoWindow = 0, Events, Opponent, Character };
  int prac_window = NoWindow;
  int prac_event = 0, prac_opponent = 0, prac_grid = 0;   // the windows' cursors (Events: a row of its list, headings too)
  practice::Fighter prac_pick;   // Character: the one under the cursor, and its costume
  practice::Combo prac_combo;
  practice::Listen prac_listen;  // Buttons asks for new ones
  static inline LobbyPlace prac_place;
  int fade_out = 0, fade_in = 0; // frames of the picture going to black (then practice opens) and coming back
};

}  // namespace launcher
