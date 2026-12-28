// A fighter action's script (ftData's action table +0x0C: the subaction events) walked the way
// ftAction_80073240 runs it: lbcommand.c's control events (0-9: end, waits, loops, subroutines,
// gotos) and the fighter's own events from 10 on, each so many words long (ftAction_803C0870).
// The replay preview runs a script up to an action's frame to learn what it did on the way: the
// effects it spawned (event 10), its command variables (19) and its sword trail (49).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

#include "hsd_model.h"

namespace launcher {

// Words of each event from 10 on (ftAction_803C0870).
inline constexpr uint8_t kScriptEventWords[49] = {5, 5, 1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3,
                                                  1, 1, 1, 7, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 3, 2, 1, 4};

// Calls `event(op, words, count, time)` for every event from 10 on that the script reaches at a
// script time `time` with `from < time <= to` (`from` negative: from the start). A replay's action
// frame is the script's frame count: an event at "frame N" has run once the counter reaches N.
template <class F>
void walk_script(const Archive& a, uint32_t script, float from, float to, F&& event) {
  if (!script) return;
  uint32_t pc = script;
  // (Its first step counts one frame at once: a plain wait before any "wait until" ends a frame early.)
  float t = -1.0f;
  uint32_t stack[16];
  int sp = 0;
  for (int guard = 0; guard < 4096; ++guard) {
    uint32_t w = 0;
    if (!a.u32(pc, &w)) return;
    const uint32_t op = w >> 26, value = w & 0x3FFFFFFu;
    switch (op) {
      case 0: return;                                                                  // end
      case 1: t += (float)value; if (t > to) return; pc += 4; continue;               // wait
      case 2: t = t > (float)value ? t : (float)value; if (t > to) return; pc += 4; continue;   // wait until
      case 3:                                                                          // loop: return point, count
        if (sp > 13) return;
        stack[sp++] = pc + 4;
        stack[sp++] = value;
        pc += 4;
        continue;
      case 4:                                                                          // loop end
        if (sp < 2) return;
        if (--stack[sp - 1] != 0) { pc = stack[sp - 2]; continue; }
        sp -= 2;
        pc += 4;
        continue;
      case 5: {                                                                        // subroutine
        uint32_t target = 0;
        if (!a.pointer(pc + 4, &target) || sp > 14) return;
        stack[sp++] = pc + 8;
        pc = target;
        continue;
      }
      case 6: if (sp < 1) return; pc = stack[--sp]; continue;                          // return
      case 7: { uint32_t target = 0; if (!a.pointer(pc + 4, &target)) return; pc = target; continue; }   // goto
      case 8: return;                                                                  // until the animation ends
      case 9: pc += 4; continue;
      default: break;
    }
    if (op - 10 >= sizeof kScriptEventWords) return;
    const uint32_t count = kScriptEventWords[op - 10];
    uint32_t words[8] = {w, 0, 0, 0, 0, 0, 0, 0};
    for (uint32_t k = 1; k < count && k < 8; ++k) a.u32(pc + 4 * k, &words[k]);
    const float at = t > 0.0f ? t : 0.0f;
    if (at > from) event((int)op, words, (int)count, at);
    pc += 4 * count;
  }
}

// A script as the game keeps it running (CommandInfo; ftAction_80073240, it_802799E4): its own timer goes on
// while the animation loops, so a script that loops by itself is not started over; one that waits for the
// animation's end (event 8) goes on as the animation starts over.
struct ScriptRun {
  uint32_t pc = 0, stack[16] = {};
  int sp = 0;
  float timer = 0;
  bool until_end = false;
  void start(uint32_t script) { pc = script; sp = 0; timer = 0; until_end = false; }
  // One frame: the animation is at `frame` and went `rate` on. `words(op, w)`: how long an event is (0: unknown).
  template <class W, class F>
  void step(const Archive& a, float frame, float rate, W&& words, F&& event) {
    if (!pc) return;
    if (!until_end) timer -= rate;
    int jumps = 0;
    for (int guard = 0; guard < 4096 && pc; ++guard) {
      if (until_end) {
        if (frame >= rate) return;
        until_end = false;
        timer = -frame;
      } else if (timer > 1e-3f) {
        return;
      }
      uint32_t w = 0, to = 0;
      if (!a.u32(pc, &w)) { pc = 0; return; }
      const uint32_t op = w >> 26, value = w & 0x3FFFFFFu;
      switch (op) {
        case 0: pc = 0; return;
        case 1: timer += (float)value; pc += 4; continue;
        case 2: timer = (float)value - frame; pc += 4; continue;
        case 3:
          if (sp > 13) { pc = 0; return; }
          stack[sp++] = pc + 4;
          stack[sp++] = value;
          pc += 4;
          continue;
        case 4:
          if (sp < 2) { pc = 0; return; }
          if (--stack[sp - 1] != 0) { pc = stack[sp - 2]; continue; }
          sp -= 2;
          pc += 4;
          continue;
        case 5:
          if (!a.pointer(pc + 4, &to) || sp > 14) { pc = 0; return; }
          stack[sp++] = pc + 8;
          pc = to;
          continue;
        case 6: if (sp < 1) { pc = 0; return; } pc = stack[--sp]; continue;
        case 7: if (!a.pointer(pc + 4, &to)) { pc = 0; return; } pc = to; if (++jumps > 1) return; continue;   // (round twice in one step: it never waits)
        case 8: until_end = true; pc += 4; return;   // (its step ends there, as the game's: never twice in a frame)
        case 9: pc += 4; continue;
        default: break;
      }
      const uint32_t count = words(op, w);
      if (!count) { pc = 0; return; }
      uint32_t e[8] = {w, 0, 0, 0, 0, 0, 0, 0};
      for (uint32_t k = 1; k < count && k < 8; ++k) a.u32(pc + 4 * k, &e[k]);
      event((int)op, e, (int)count);
      pc += 4 * count;
    }
  }
};

inline uint32_t fighter_event_words(uint32_t op, uint32_t) { return op - 10 < sizeof kScriptEventWords ? kScriptEventWords[op - 10] : 0; }
// Items' events from 10 on (it_803F22A8; a sound's length by its kind, it_8027978C).
inline uint32_t item_event_words(uint32_t op, uint32_t w) {
  switch (op) {
    case 10: return 5;
    case 11: return 6;
    case 16: { const uint32_t k = (w >> 18) & 0xFF; return k <= 2 ? 3 : k == 10 || k == 11 ? 3 : 2; }
    default: return op >= 12 && op <= 25 ? 1 : 0;
  }
}

}  // namespace launcher
