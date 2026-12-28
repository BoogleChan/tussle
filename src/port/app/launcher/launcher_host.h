// The launcher in the game window: reads the controllers and the keyboard, paces frames, and turns
// the menu's outcome into playing, quitting or restarting the program.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <string>
#include "event_clip.h"
#include "launcher.h"
#include "settings.h"

namespace online::lobby::service { struct Card; }   // lobby_service.h

namespace launcher {

struct Result {
  Outcome outcome = Outcome::Play;
  std::string page;   // after a Restart: the page to open again, or "play"
};

// Shows the launcher until the player plays, quits or changes something that needs a restart.
// The renderer must be running (gx::init done); the caller calls gx::init again afterwards.
// `crt_status`: what CRT mode is doing this session (shown on the CRT page).
Result run(app::Settings& settings, const std::string& settings_path, void* hwnd, const std::string& start_page,
           const char* version, const std::string& crt_status);

// The in-game menu, between two game frames on the simulation thread (host::set_pause_hook): the
// same pages over the paused game, with Resume for Play. Settings needing a restart are shown but
// not changeable. `should_close` is asked every frame and closes it when true. Returns Play (resume)
// or Quit; None when it cannot open this frame (the GX stream is mid-command: try the next one).
// `page`: the page to open (empty: the main page). Another page than the main one was asked for by a
// row of Melee's own menus (Data > Replay), and B on it closes the menu, back to that menu.
Outcome run_in_game(app::Settings& settings, const std::string& settings_path, void* hwnd, const char* version,
                    const std::string& crt_status, std::function<bool()> should_close, const std::string& page = std::string());

// The launcher over the running game: the main launcher once the game has booted. It draws one frame
// for each of the game's, between them (live_frame from host::set_pause_hook), with the game's picture
// in its preview window; meanwhile the game goes on muted and sees no buttons held, and the rows that
// have one put it in a preview scene (preview_scene.h). Every setting can be changed: one that needs
// the program started again comes back as Restart.
struct LiveOptions {
  app::Settings* settings = nullptr;
  std::string settings_path;
  void* hwnd = nullptr;
  const char* version = "";
  std::string crt_status;
  std::function<void()> apply;   // a setting changed: put the settings into effect now
};
// Opens it at `page` ("main" when empty). False when it cannot (the disc's font is missing).
bool live_open(const LiveOptions& options, const std::string& page);
bool live_is_open();
// One frame of it. None while it stays open (or could not draw this frame); Play when it closed back to
// the game; Quit; Restart with *page the page to open again ("play" to go straight back to the game).
Outcome live_frame(std::string* page);

// The settings and window that everything drawn over the game's own frame uses (the windows and pictures below; main.cpp, once).
void corner_options(const LiveOptions& options);

// Solo practice (lobby_practice.h), with the settings and window of corner_options. set_practice_start: how Training CE
// is started from the lobby's screens (the Native engine's host; without it they offer none). practice_settings,
// practice_save, practice_profile: lobby_practice.json, and the profile last used with a controller (false: none).
// notice_open: the window's pictures loaded (a held picture hides the time it takes); notice_draw: from the game's frame
// overlay; notice_close: before the lobby's screens or the select need the memory.
// The room's match in that window: practice_live_reset, a game of it; practice_live_feed, its stream's bytes as they come;
// practice_live_lost, true when it has to be given again from its start (its memory was taken: the launcher was open);
// practice_live_step, once a frame before notice_draw: a frame on, true when there is a picture; practice_live_summary:
// who plays, whether it is over and who won (null: no game yet).
using PracticeStart = std::function<std::string(const practice::Settings&, int controller, const LobbyProfile*)>;
void set_practice_start(PracticeStart start);
// The replay timeline's parts for Training CE's Lab (ReplayAccess::lab): source_host.cpp's lab_part; empty or why not.
using LabPart = std::function<std::string(const std::string& replay, int32_t start, int32_t end, int you, bool still, bool now)>;
void set_lab_part(LabPart lab);
practice::Settings practice_settings();
void practice_save(const practice::Settings& s);
bool practice_profile(int controller, LobbyProfile& out);
// room: with the pictures of the room between its matches; notice_draw then takes the room, and the 60ths since the last.
void notice_open(bool room = false);
void notice_draw(const practice::Window& w, float hold, uint16_t buttons, const spectate::Room* room = nullptr, int steps = 0);
void practice_taken(uint16_t out[2]);   // the in-game menu's and the clip's buttons: the player's own, before the room's
// Spectating a room in a window over the lobby (lobby_spectate.h; Menu::spectate_*). The notice's own view with the
// window's pictures: spectate_open in notice_open's place (notice_close closes it). spectate_draw: from the game's frame
// overlay (own false), or a frame of its own, presented, while the game draws none (own). seen: the frame of the match in
// the game's picture, taken for the window; INT32_MIN: the picture isn't the match's. steps: 60ths since the last.
struct SpectateFrame {
  const spectate::Show* show = nullptr;
  const spectate::Room* room = nullptr;
  const std::vector<spectate::Death>* deaths = nullptr;
  const practice::Window* notice = nullptr;
  float hold = 0;
  uint16_t buttons = 0x10;
  int32_t seen = INT32_MIN;
  int steps = 0;
  bool own = false;
  bool behind = false;               // the game's picture is the room's select: what is behind the window over it
};
bool spectate_open(bool over_select);   // over the room's select, else the lobby's page; false: its pictures aren't on the disc
void spectate_new_match();
void spectate_draw(const SpectateFrame& f);
struct SpectateInput { spectate::Keys keys; uint16_t held = 0; };
SpectateInput spectate_input();      // pressed since the last call; what the controllers hold
void spectate_sound(int kind);       // menu_sounds.h
// The lobby's page opens again as it was when Y left it for the window.
void spectate_return();
void set_watch_start(std::function<void()> start);   // Y on the lobby's page: just before the select is entered
// Over the room's character select: its pictures (select_open while a held picture hides the time it takes, select_keep:
// again if something else took them), the profile maker of the player on `controller`, and each frame's picture, with a
// guest's word about the line (docs/lobby-ports-2026-12-23.md).
void select_open();
void select_keep();
bool profile_open(int controller, int local);
bool profile_step();                  // a frame on; false: closed
void profile_close();
void select_draw(const std::string& a, const std::string& b, int open);
online::lobby::service::Card profile_card(const LobbyProfile& p);
// The save's name tags (name_tags.h) from the game, and one made in the profile maker for the game to save.
void name_tags_set(std::vector<std::string> tags);
bool name_tag_take(std::string& tag);
void notice_sync(int open, int t);   // "Syncing" in the middle, at an online event's start: 0-9 open, frames since it began
// A room's match whose games have not connected yet: the window over the stage select (Menu::link_draw).
struct LinkWindow {
  int open = 0;            // 0-9
  int q = 0;               // frames since it opened
  int try_no = 2;          // the try's number, in the ring
  int pop = 99;            // frames since that number went up
  float lap = -1;          // the beam: -1 to 0 on its way in, then 0 to 1 round the ring (a try's 8 seconds)
  int who = 0;             // the match was called off: 1 by this PC's player, 2 by another (who_name)
  std::string who_name;
  int wq = 0;              // frames since
  int dq = 0;              // frames since everyone was connected and back on the left
  bool can_back = true;    // B is offered
  // The relay (the room carries the match's packets; online/lobby_relay.h). ask: 1 this player reads what it costs,
  // 2 they asked the other player, 3 another player asks them (ask_name: who was asked, who asks, who said no).
  bool can_relay = false;  // X is offered
  int ask = 0;
  std::string ask_name;
  int said = 0;            // frames left of "<ask_name> said no to the relay."
  bool relay = false;      // the match connects through the relay (orange where a direct connection is gold)
  // The match's players. away: on the right (being reached when the window opened); run: 0, then 0-1 once reached (the
  // beam out to them, their icon riding back); ok: on the left with the others.
  struct Player { std::string name; int character = -1, costume = 0; bool away = false; float run = 0; bool ok = false; };
  Player p[4];
  int n = 0;
};
void notice_link(const LinkWindow& w);
void practice_live_reset(const std::string& match, uint32_t game);
void practice_live_feed(const uint8_t* bytes, size_t size);
bool practice_live_lost();
bool practice_live_step();
const replay::Summary* practice_live_summary(bool* over);
void notice_close();

// The results screen's highlights (docs/results-highlights-2026-12-21.md), with the settings and window of
// corner_options. highlights_open: a finished match's stream (kept until highlights_close); its KOs are picked and its
// models loaded on a thread of their own. highlights_state: 0 none, 1 loading, 2 ready. highlights_step: one frame of
// the reel on when `on`, then what it shows. highlights_draw: the picture there, from the game's frame overlay.
// HighlightsTabs: the big window's (docs, "The big window's tabs"). The step reads what the controllers hold, runs the tab
// open and says what the game has to know of it. The models are the reel's and the timeline's alike: a far frame is made
// ready on the loading thread, the last picture kept meanwhile.
struct HighlightNow {
  int by = 0, who = 0;           // ports
  int32_t ko = 0;                // the match's frame (0 is GO)
  int hits = 0, damage = 0;      // a combo that took no stock (highlights.h); 0: a KO
  float bright = 0;              // 0 black, 1 as it is
};
struct HighlightsTabs {
  bool big = false;              // the window is open
  Buttons held;
  std::string path;              // the match's replay file, empty while it isn't written
  std::string practice, manager; // why Training CE, or the replay manager, can't be opened now; empty: they can
  float timeline = 0, page = 0;  // how far each tab's inside has come (the reel goes in the first half)
  Texture card;                  // the player cards' frame
  int tab = 0;                   // from here on: the step's answer. 0 the highlights, 1 the timeline, 2 the replay manager
  bool playing = false, cut = false, use = false;
  int zoom = 0;
  bool back = false;             // B left the window
  bool practise = false;         // the game goes to Training CE's Lab
  bool open_manager = false;
};
// `clips`: the frames marked with the clip buttons; `start_at`: when it was played, as the file's metadata has it.
void highlights_open(std::function<std::vector<uint8_t>()> stream, std::vector<int32_t> clips, std::string start_at);
int highlights_state();
bool highlights_step(bool on, HighlightNow& now, HighlightsTabs& tabs);
void highlights_draw(float x0, float y0, float x1, float y1, float alpha);
void highlights_close();
// The same match's statistics, worked out on that thread before the models: 1 and `out`, 0 not yet, -1 none.
int highlights_stats(const replay::Stats*& out);
// Training CE's event menu: its television's recorded examples (event_clip.h), with the settings and window of
// corner_options. clips_step, once a frame of the menu: the clip wanted (`file`: its bytes, which stay), its frame from 0,
// and where it is shown, `bright` 0 not at all. Loading, and going to a far frame, are on a thread of their own: 1 until
// they are done, then 2 with the clip's length and what the player held on that frame; 0 it can't be shown.
// clips_draw: from the game's frame overlay. clips_close: the menu is left; what is still loading ends by itself.
struct ClipAsk {
  std::string name;
  const uint8_t* file = nullptr;
  size_t size = 0;
  int32_t frame = 0;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0, bright = 0;
};
struct ClipNow { int32_t length = 0; ClipPad pad; };
int clips_step(const ClipAsk& ask, ClipNow& now);
void clips_draw();    // into the game's command stream, from the menu's own draw
void clips_tick();    // each finished frame: closes them once the menu has stopped asking (an event was entered)
void clips_close();

// Reads Melee's menu sounds from the disc and hands them to the audio output. Before audio_open.
void load_sounds();

// YouGame's sign-in, for the menus of both engines: ready to ask about (once a run; a saved one is checked), and a new code
// on its way to the player, each frame while one may come: copied, and YouGame's page opened in the browser, once a code.
void yougame_ready(const std::string& settings_path);
void yougame_show_code(void* hwnd);

// Asks for the disc image with Windows' open dialog. Empty when cancelled.
std::string pick_disc(void* hwnd, const std::string& current);

// Starts this program again with the same command line, minus every option the launcher's
// settings own (they are in settings.ini now), plus --launcher-page <page> or --play. Then ends this one.
[[noreturn]] void relaunch(const std::string& page);

}  // namespace launcher
