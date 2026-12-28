// The port's video and CRT settings on Melee's own Options > Screen Display, named Video, for Native
// (docs/video-menu-mockup-2026-12-23.md): MuHostApi::video_menu. A setting that starts the picture again is tried: it is in
// effect, but the settings file has the old one until the player keeps it, so a picture that never comes back is
// undone by itself, and by starting the program again.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace mu_video {
// abi/mu_host.h's MU_VIDEO_OUTPUT ... (checked in video_menu.cpp).
enum Setting { Output, Mister, Lz4, Lines, TvType, Clock, Display, Window, Sync, VrrDelay, Flip, Reflex, Top, Bottom, Wait, Budget,
               Room, Tear, Load, Aspect, Width, Wide, HPos, VPos, Resolution, Aa, Textures, Shaders, Renderer, Deflicker, Beam,
               Bright, Gamma, Scan, Start, Lcd, Timing, Count };
}  // namespace mu_video

namespace video_menu {
// What main.cpp and the CRT module know, for the status.
struct Timing {
  bool timed = false;            // frame delay, on a CRT or a flat panel, or VRR + frame delay
  int crt = 0;                   // 0 none, 1 on this PC, 2 a MiSTer
  int beam = 0;                  // the beam simulator's refreshes a frame
  long late = 0, torn = -1;      // -1: not counted
  int tear_line = -1, tear_lines = 0;
  std::string crt_mode;          // its line for the player
};
// The settings, kept by main.cpp; all on the game's thread.
struct Link {
  std::function<int(int setting)> get;
  std::function<void(int setting, int value)> set;
  std::function<std::vector<std::pair<int, int>>()> sizes;   // the window's, for the shape set
  std::function<std::function<void()>()> remember;           // the settings as they are: called, it puts them back
  std::function<void()> live;                                // what changes while the picture runs, into effect
  std::function<void()> save;
  std::function<Timing()> timing;
  std::function<void()> reset;                               // its counts
  std::function<std::vector<std::string>()> find_misters;    // takes half a second: on another thread
  std::function<std::string()> mister;                       // the address set, "" the first one found
  std::function<void(const std::string&)> set_mister;
  std::function<void(std::function<void()>)> post;           // runs a job off the game's thread
  void* window = nullptr;
  bool crt_available = false;
};
void link(Link link);   // none: the screen is the game's alone
int32_t call(int32_t op, int32_t a, int32_t b, void* io);
// Each frame, before the game's: true once when the renderer is to be made again with the settings as they are;
// restarted() when that is done.
bool restart_due();
void restarted();
bool asking();          // a setting is being tried: the in-game menu, which saves the settings, stays closed
void undo_unkept();     // before the settings are saved elsewhere (the program ends)
}  // namespace video_menu
