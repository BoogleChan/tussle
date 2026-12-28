// The player's settings: one plain text file of key=value lines (settings.ini beside the game by
// default). The game reads it at start; the launcher reads and writes the same file.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include "render_options.h"

namespace app {

// GameCube PAD button bits, for the menu buttons.
constexpr uint16_t kPadLeft = 0x0001, kPadRight = 0x0002, kPadDown = 0x0004, kPadUp = 0x0008, kPadZ = 0x0010,
                   kPadR = 0x0020, kPadL = 0x0040, kPadA = 0x0100, kPadB = 0x0200, kPadX = 0x0400, kPadY = 0x0800,
                   kPadStart = 0x1000;
constexpr uint16_t kDefaultMenuButtons = kPadL | kPadR | kPadA | kPadDown;
// The clip buttons (marking a moment of a match in its replay): D-pad Down.
constexpr uint16_t kDefaultClipButtons = kPadDown;
// "L+R+A+DDOWN", "OFF" for none; and back (unknown names are skipped, nothing known gives `fallback`).
std::string menu_buttons_text(uint16_t mask);
uint16_t parse_menu_buttons(const std::string& text, uint16_t fallback);
// For the menu: "L+R+A+Down" (Up, Down, Left and Right are the D-pad), "Off".
std::string menu_buttons_label(uint16_t mask);

// CRT mode (app/crt_mode.cpp): Switchres puts the CRT into the game's own mode, and frame delay
// starts each frame from the beam. Everything that depends on the TV or the driver is here.
struct CrtSettings {
  bool enabled = false;
  // Where the CRT is: "emudriver", on this PC's AMD card through CRT Emudriver; or "mister", on a
  // MiSTer running the Groovy core, which the picture is streamed to over the network.
  std::string output = "emudriver";
  std::string mister_host;         // the MiSTer's address; empty: the first one found on the network
  bool mister_lz4 = false;         // compress the pictures (for a slow network); raw is the lowest latency
  bool interlaced = true;          // 480i; false: 240p
  std::string display = "auto";    // the display on the AMD card; or \\.\DISPLAYn, a digit, part of a GPU name
  std::string monitor = "generic_15";   // Switchres monitor preset
  int super_width = 2560;          // 0: plain 640 wide
  double h_size = 1.0;             // picture width
  int h_shift = 0, v_shift = 0;    // picture position
  int top_overscan = 0;            // first picture lines the set hides: a flip there is unseen (the tear test measures it)
  int bottom_overscan = 0;         // last picture lines it hides
  int flip_delay = 3;              // lines into vblank before a flip (a driver whose count runs early)
  double quantile = 0.98;          // share of recent frames the start time covers
  int online_reserve = 8;          // online: game frames one tick leaves room for (8: a full 7-frame rollback)
};

struct Settings {
  std::string iso;                 // the Melee NTSC 1.02 disc image
  // The engine (Settings > Game > Engine): "recomp", the translated game; or "native", the Source Port
  // (melee_game.dll, the Melee decomp built natively). Both are in this program; --engine overrides it.
  std::string engine = "native";
  gx::RenderOptions video;         // renderer, window, picture
  int volume = 70;                 // master volume 0..100
  int voices = 0;                  // the fighters' and the announcer's: 0 the game's language's, 1 Japanese, 2 English
  int css_style = 0;               // the character select: 0 Melee's, 1 Smash 64's (Data > Cosmetics > Character select)
  int css_pose = 0;                // its pose when chosen: 0 any victory, 1 to 3 that one, 4 the select pose
  int music = 100;                 // music volume 0..100 (Slippi's jukebox)
  int delay = 2;                   // Slippi Online input delay, frames
  // "Auto delay" (MU's): each match takes its delay from the measured ping (a quarter of the round trip,
  // 2 to 4 frames); `delay` is used when no ping comes (an opponent on Slippi Dolphin). Off by default.
  bool auto_delay = false;
  int chat = 0;                    // 0 on, 1 Direct only, 2 off
  bool spectator = true;           // Slippi spectator server (the Launcher's broadcast reads it)
  int spectator_port = 51441;
  // "Variable online delay" (MU's online late controller read, host/late_read.h): Native, 1v1, when the
  // connection has room, the game runs one frame less delay and waits inside each frame instead. Off
  // by default, as in MU.
  bool variable_delay = false;
  // "Early inputs" (MU's early_input.h): a controller change goes to the other player the moment it
  // happens, to every peer whose build takes it (this build's Native, Melee Unlocked's Source Port).
  bool early_inputs = true;
  int other_skins = 1;                // Cosmetics: other players' skins in a lobby's rooms; 0 only this player's own
  // "Offline delay" (MU's offline input delay): 0 off, else the frames a human's pads reach the game
  // late in offline matches, so offline feels like online. 2 frames by default (Slippi's online default;
  // MU's is off).
  int offline_delay = 2;
  // Flat panels (not CRT mode, not the beam simulator): 0 Standard (V-Sync as set); 1 VRR, every frame
  // presented the moment it is finished (for G-Sync or FreeSync: the display waits for it, no tearing);
  // 2 Frame delay, the CRT path's beam-timed frame delay on a fixed-refresh panel of 60 Hz or more (each
  // frame starts as late as its work allows and flips in vertical blanking; above 60 Hz the game keeps
  // its own 60 Hz clock and aims each frame at the next refresh it can reach). Read at start.
  int display_pacing = 0;
  // VRR (display_pacing 1) with frame delay's timing (crt/vrr_pacer.h): each frame flipped its work budget
  // after its tick, the game at 59.94 Hz, the beam simulator's refreshes at fixed steps. Off: every frame
  // presented the moment it is finished. Read at start.
  bool vrr_frame_delay = false;
  // NVIDIA Reflex low-latency mode (gx_core.h): 0 Off, 1 On, 2 On + Boost (GPU clocks kept up between
  // frames). NVIDIA GPUs only, on either renderer; not with CRT mode, flat-panel frame delay or the
  // beam simulator, which time each frame themselves. Applies live.
  int reflex = 1;
  bool ping_display = true;        // Settings > Online > Ping display: the other players' pings in the top left of a match
  bool input_suggestions = true;   // Slippi 3.7.0 "SlippiInputSuggestions": mid-frame inputs for the other player's predictions
  // Held together on any controller, these open the menu while the game runs (GameCube PAD bits;
  // 0: never). Written as e.g. "L+R+A+DDOWN" in settings.ini.
  uint16_t menu_buttons = kDefaultMenuButtons;
  uint16_t clip_buttons = kDefaultClipButtons;
  bool menu_buttons_on = true;     // Options > Controllers > Shortcuts: off, the buttons are kept but do nothing
  bool clip_buttons_on = true;
  uint16_t menu_mask() const { return menu_buttons_on ? menu_buttons : 0; }
  uint16_t clip_mask() const { return clip_buttons_on ? clip_buttons : 0; }
  int replay_audio = 0;            // replays play with: 0 music and sound, 1 sound only, 2 nothing
  // Phillip's AI (runtime/hle/phillip_ai.h): each port's AI (empty: none, the port is not Phillip's;
  // a preset, "*" Auto, "@master", "@mang0" (phillip_models.h); else a model's name), so several ports can
  // be Phillip's at once, each with its own AI, and play each other; and the player each port's plays
  // like (empty: the model's own default; settings.ini's older "ai_name" is for all four). settings.ini's older "ai_port"/"ai_ports" with one "ai_model"
  // are still read.
  std::string ai_models[4];
  int ai_ports() const { int m = 0; for (int i = 0; i < 4; ++i) if (!ai_models[i].empty()) m |= 1 << i; return m; }
  std::string ai_names[4];
  bool rumble = true;
  bool auto_update = true;         // new releases are downloaded while the launcher is open and put in at the next start (runtime/online/updater.h)
  bool background_input = true;    // controllers keep playing while another window has focus
  // Slippi optional codes (presentation only, and the same as Slippi Dolphin's own switches).
  bool pal_stock_icons = false;
  bool no_screen_shake = false;
  bool lagless_fod = false;
  bool freeze_fd = false;            // Slippi: Freeze Final Destination Background
  bool center_2p_hud = false;        // Slippi: Center Align 2P HUD
  bool flash_red_lcancel = false;    // Slippi: Flash Red on Failed L-Cancel
  bool friendly_indicators = false;  // Slippi: Show Friendly Player Indicators
  std::string user_dir;            // Slippi user folder (user.json); empty: the default
  std::string replay_dir;          // where .slp files go; empty: the default
  bool slippi_replays = true;      // the replay list shows Slippi's replays too (its own folders, only read)
  bool timeline_simple = true;     // the replay page's timeline as it was left: the simple bar, or each player's lane
  std::string card_dir;            // memory card A folder; empty: the default
  // Controllers (app/controls.h): which device feeds each port (port1..port4) and every binding
  // that differs from its default (bind.<device>.<action>), as written in the file.
  std::vector<std::pair<std::string, std::string>> controls;
  CrtSettings crt;
};

// Reads `path` into `out`; keys not in the file keep their value in `out`. False when the file
// cannot be opened (a first start), with `out` unchanged.
bool load_settings(const std::string& path, Settings& out);
// Writes every key, replacing the file. False when it cannot be written.
bool save_settings(const std::string& path, const Settings& settings);

}  // namespace app
