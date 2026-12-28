// A match's clues (clues.py) and files of inputs (truth.py, search.cpp).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "engine.h"

struct Clue { uint8_t there, stocks; uint16_t action; float x, y, facing, percent, anim; };
static_assert(sizeof(Clue) == 24);
struct Match {
  engine::Setup setup;
  int32_t last = 0;
  std::vector<Clue> clues;
  bool blurred = false; float off = 0; int32_t shift = 0;   // blur.py's: how far off a place can be, and how many frames a change of action
  int frames() const { return last - setup.first + 1; }
  const Clue& clue(int i, int k) const { return clues[2 * i + k]; }
  void load(const char* path) {
    FILE* f = std::fopen(path, "rb");
    char tag[4]; uint8_t head[20];
    if (!f || std::fread(tag, 1, 4, f) != 4 || (std::memcmp(tag, "CLUE", 4) && std::memcmp(tag, "BLUR", 4)) || std::fread(setup.info, 1, 0x138, f) != 0x138 || std::fread(head, 1, 20, f) != 20) { std::fprintf(stderr, "can't read %s\n", path); std::exit(2); }
    std::memcpy(&setup.seed, head, 4); std::memcpy(&setup.codes, head + 4, 4);
    setup.frozen = head[8]; setup.ports[0] = head[9]; setup.ports[1] = head[10];
    std::memcpy(&setup.first, head + 12, 4); std::memcpy(&last, head + 16, 4);
    blurred = tag[0] == 'B';
    if (blurred && (std::fread(&off, 4, 1, f) != 1 || std::fread(&shift, 4, 1, f) != 1)) std::exit(2);
    clues.resize(2 * frames());
    if (std::fread(clues.data(), 24, clues.size(), f) != clues.size()) { std::fprintf(stderr, "%s is cut short\n", path); std::exit(2); }
    std::fclose(f);
  }
};
// An attack or a special begun again has the same action, but its pose starts over.
inline bool same_pose(const engine::Seen& s, const Clue& c) {
  const bool attack = (c.action >= 44 && c.action <= 69) || c.action >= 341;
  return !attack || !(std::fabs(s.anim - c.anim) > 1.5f);
}
// How far off a place may be: 0, exact, or once the search has given up on the last bits of a number, VSLP_NEAR's worth.
inline float g_near = 0;
inline bool g_whole = false;   // the percent as the screen shows it, a whole number
inline bool place(float a, float b) { return !std::memcmp(&a, &b, 4) || std::fabs(a - b) < g_near; }
inline bool same(const engine::Seen& s, const Clue& c) {
  if (c.there == 2) return true;   // not seen
  if (s.there != (c.there != 0)) return false;
  return !s.there || (s.action == c.action && s.stocks == c.stocks && place(s.x, c.x) && place(s.y, c.y) && s.facing == c.facing && (g_whole ? std::floor(s.percent) == c.percent : !std::memcmp(&s.percent, &c.percent, 4)) && same_pose(s, c));
}
inline std::vector<engine::Input> read_inputs(const char* path) {
  std::vector<engine::Input> v;
  FILE* f = std::fopen(path, "rb");
  if (!f) { std::fprintf(stderr, "can't read %s\n", path); std::exit(2); }
  int8_t b[8];
  while (std::fread(b, 1, 8, f) == 8) { engine::Input i; i.x = b[0]; i.y = b[1]; i.cx = b[2]; i.cy = b[3]; i.trigger = (uint8_t)b[4]; std::memcpy(&i.buttons, b + 6, 2); v.push_back(i); }
  std::fclose(f);
  return v;
}
// The frames whose seed was set, beside the inputs: "frame SEED" lines.
inline std::map<int, uint32_t> read_seeds(const char* path) {
  std::map<int, uint32_t> m;
  if (FILE* f = std::fopen((std::string(path) + ".seeds").c_str(), "r")) { int a; unsigned b; while (std::fscanf(f, "%d %x", &a, &b) == 2) m[a] = b; std::fclose(f); }
  return m;
}
inline void write_inputs(const char* path, const std::vector<engine::Input>& v) {
  FILE* f = std::fopen(path, "wb");
  for (const auto& i : v) { int8_t b[8] = {i.x, i.y, i.cx, i.cy, (int8_t)i.trigger, 0, 0, 0}; std::memcpy(b + 6, &i.buttons, 2); std::fwrite(b, 1, 8, f); }
  std::fclose(f);
}
