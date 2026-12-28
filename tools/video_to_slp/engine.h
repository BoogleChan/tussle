// The game library without the rest of the program: no window, picture, sound or menus. One match is set up from a file
// of facts (clues.py), then stepped a frame at a time with any inputs, kept, and gone back to.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine {

struct Input {            // one player's controller, as a replay keeps it
  int8_t x = 0, y = 0, cx = 0, cy = 0;
  uint8_t trigger = 0;    // the analog trigger, 0 to 140 (a click is 140)
  uint16_t buttons = 0;   // the controller's own bits: A 100, B 200, X 400, Y 800, Z 10, R 20, L 40, D-pad 1 2 4 8, Start 1000
  bool operator==(const Input& o) const {
    return x == o.x && y == o.y && cx == o.cx && cy == o.cy && trigger == o.trigger && buttons == o.buttons;
  }
};
struct Seen {             // one player after a frame
  bool there = false;
  uint16_t action = 0;
  uint8_t stocks = 0;
  float x = 0, y = 0, facing = 0, percent = 0, shield = 0, anim = 0;
};
struct Moving {           // what no picture shows but the next frames follow from
  float self_x = 0, self_y = 0, hit_x = 0, hit_y = 0, ground_x = 0, hitlag = 0; uint8_t jumps = 0, air = 0;
};
const Moving& moving(int k);   // of the frame just played
struct Pair {
  Input p[2];
  uint32_t seed = 0;      // not 0: the random seed is set to this as the frame begins, as a replay's own frames do
};
uint32_t after(uint32_t seed, int draws);   // the seed so many random numbers later (or, below 0, earlier)
struct Result { Seen p[2]; bool ended = false; };

struct Page;              // 4 KB of the game's memory, shared between the states that have it the same
struct Group;             // 64 pages in a row, shared the same way
struct State {
  int32_t frame = 0;      // the next frame to play
  std::vector<std::shared_ptr<Group>> groups;
  Pair before;
  uint32_t seed = 0;
};
using StateP = std::shared_ptr<State>;

struct Setup {
  uint8_t info[0x138];
  uint32_t seed = 0, codes = 0;
  uint8_t frozen = 0;
  int ports[2] = {0, 1};
  int32_t first = -123;
};

// Runs `body` with the match waiting before its second frame (the game plays the first, -123, before it first asks; no
// input matters there). The process ends with `body`.
void run(const std::string& library, const std::string& iso, const Setup& s, void (*body)());

StateP keep();                       // the match as it is now
void go_to(const StateP& s);         // back (or across) to a kept state
Result step(const Pair& in);         // plays one frame
int32_t next_frame();
uint32_t seed_now();

struct Times { uint64_t steps = 0, keeps = 0, returns = 0, pages_kept = 0, pages_put = 0; double step = 0, keep = 0, ret = 0; };
Times& times();
size_t covered();                    // bytes a state covers
double now();
void process(const Input& in, float out[5], uint32_t* buttons);   // as the game's pad code makes them

}  // namespace engine
