// Training CE's event menu: the recorded example of an event (docs/event-menu-2026-12-24.md, "The recordings"). A clip
// is a Slippi event stream recorded in the event itself with scripted controllers (tools/event_clips/), packed. The
// replay preview draws it (Menu::clip_*); the Native engine's menu says where (MuHostApi::event_clip).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace launcher {

// What a player's controller held on a frame, as the game polled it.
struct ClipPad {
  uint16_t buttons = 0;          // PAD_BUTTON_*
  int8_t stick_x = 0, stick_y = 0, sub_x = 0, sub_y = 0;
  float trigger_l = 0, trigger_r = 0;
};

struct EventClip {
  int player = 0;                // whose controller the menu shows (port 0-3)
  int32_t from = 0, to = 0;      // the frames shown, both included
  float zoom = 1, x = 0.5f, y = 0.5f;   // the part of the game's picture shown: how much larger, and around where in it
  std::vector<uint8_t> stream;   // payload sizes, game start, frames
  std::vector<ClipPad> pads;     // from `from` on
  // What an event puts on the stage itself, which a replay doesn't have: Slalom's poles (state: 0 comes, 1 there, 2 goes;
  // `next`: the small one, after the one to pass), and Under Fire's lava, its height on each frame.
  struct Pole { int32_t frame = 0; float x = 0; int state = 0; bool next = false; };
  std::vector<Pole> poles;
  std::vector<std::pair<int32_t, float>> lava;
  std::vector<uint8_t> pole_file;   // Training CE's wavedash.dat, by the caller when there are poles
};

// The packed file (tools/event_clips/pack.py) opened. False: not one.
bool open_clip(const uint8_t* bytes, size_t size, EventClip& out);

}  // namespace launcher
