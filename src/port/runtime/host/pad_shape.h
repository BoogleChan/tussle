// What the player set for one controller, beyond which button does what (Options > Controllers > Mapping): each direction of
// its sticks can be mapped by itself, its sticks calibrated, given a dead zone and a range, its triggers a start and a top.
// With nothing set every value passes through untouched, bit for bit. As precise as Dolphin's settings for the same pads.
// Also the controller ruleset's one rule for remapping: a button already used trades places (pad_place).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
#include "input_bindings.h"

namespace host {

// A controller as it reads itself: buttons as its family names them, triggers 0 to 255, sticks -128 to 127.
struct PadRaw {
  uint32_t buttons = 0;
  uint8_t left = 0, right = 0;
  int8_t lx = 0, ly = 0, rx = 0, ry = 0;
};

inline constexpr int kGateWays = 32;
struct StickGate {   // a stick, measured: its middle, and how far it goes each of 32 ways from there, 1 a full push
  bool on = false;
  float cx = 0, cy = 0;
  float edge[kGateWays]{};
};
struct PadShape {
  struct Stick { int dead = 0, range = 100; StickGate gate; };   // percent
  struct Trigger { int start = 0, top = 100; };                   // percent of its travel; the click is L's or R's own level
  Stick stick[2];                                                  // the control stick, the C-stick
  int push = 50;                                                   // how far the control stick goes with the modifier held
  Trigger trig[2];
};
// What a calibrated edge gives: 96 of the pad's units, a little past Melee's full 80, as a GameCube stick (and Dolphin's) does.
inline constexpr float kGateUnits = 96.0f;

inline constexpr uint32_t kPadStickBits = PAD_IN_LS_UP | PAD_IN_LS_DOWN | PAD_IN_LS_LEFT | PAD_IN_LS_RIGHT |
                                          PAD_IN_RS_UP | PAD_IN_RS_DOWN | PAD_IN_RS_LEFT | PAD_IN_RS_RIGHT;
inline int percent_level(int pct) { return (pct * 255 + 50) / 100; }
// A level so that `value > level` means "at least pct of the way".
inline int press_level(int pct) { return (pct * 255 + 99) / 100 - 1; }
inline int level_percent(int level) { return (level * 100 + 127) / 255; }

// How far the stick directions in `mask` are pushed, 0 to 128.
inline int stick_way(uint32_t mask, const PadRaw& in) {
  int v = 0;
  auto way = [&](uint32_t bit, int n) { if ((mask & bit) && n > v) v = n; };
  way(PAD_IN_LS_UP, in.ly); way(PAD_IN_LS_DOWN, -in.ly); way(PAD_IN_LS_RIGHT, in.lx); way(PAD_IN_LS_LEFT, -in.lx);
  way(PAD_IN_RS_UP, in.ry); way(PAD_IN_RS_DOWN, -in.ry); way(PAD_IN_RS_RIGHT, in.rx); way(PAD_IN_RS_LEFT, -in.rx);
  return v;
}
inline int way_travel(int way) { return way >= 127 ? 255 : way * 255 / 127; }   // as a trigger's travel
inline bool stick_way_pressed(uint32_t mask, int level, const PadRaw& in) {
  return (mask & kPadStickBits) && way_travel(stick_way(mask, in)) > (level ? level : kDefaultTriggerClick);
}
// An input's strength as a stick push: a direction or a trigger as far as it is, a button all the way.
inline int push_of(uint32_t mask, const PadRaw& in, uint32_t analog_l, uint32_t analog_r) {
  int v = stick_way(mask, in);
  auto more = [&](int n) { if (n > v) v = n; };
  if (mask & analog_l) more(in.left * 127 / 255);
  if (mask & analog_r) more(in.right * 127 / 255);
  if (in.buttons & mask & ~(analog_l | analog_r | kPadStickBits)) more(127);
  return v;
}

// The edge in direction `a`: on the straight line between the two measured ways beside it.
inline float gate_edge(const StickGate& g, float a) {
  constexpr float two_pi = 6.2831853f, step = two_pi / kGateWays;
  float p = a / step;
  p -= std::floor(p / kGateWays) * kGateWays;
  const int i = (int)p % kGateWays, j = (i + 1) % kGateWays;
  const float px = g.edge[i] * std::cos(i * step), py = g.edge[i] * std::sin(i * step);
  const float sx = g.edge[j] * std::cos(j * step) - px, sy = g.edge[j] * std::sin(j * step) - py;
  const float k = std::cos(a) * sy - std::sin(a) * sx;
  return std::fabs(k) < 1e-6f ? g.edge[i] : (px * sy - py * sx) / k;
}
inline float octagon(float a) {   // the game's gate that way, 1 at its corners
  constexpr float s = 0.78539816f, h = 0.39269908f;
  const float q = a - std::floor(a / s) * s;
  return std::cos(h) / std::cos(q - h);
}
// A new reading while the stick is rolled around its edge: each way keeps the farthest it was, taken where the line from the
// reading before crosses it, so a quick roll leaves no gaps (as Dolphin measures one).
inline void gate_measure(StickGate& g, float x0, float y0, float x1, float y1) {
  for (int i = 0; i < kGateWays; ++i) {
    const float a = i * 6.2831853f / kGateWays, dx = std::cos(a), dy = std::sin(a), sx = x1 - x0, sy = y1 - y0;
    const float k = dx * sy - dy * sx;
    if (std::fabs(k) < 1e-9f) continue;
    const float t = (x0 * sy - y0 * sx) / k, u = (x0 * dy - y0 * dx) / k;
    if (t > 0 && u >= -1e-6f && u <= 1 + 1e-6f && t > g.edge[i]) g.edge[i] = t;
  }
}
inline bool gate_closed(const StickGate& g) {
  for (float e : g.edge) if (!(e > 0.5f)) return false;
  return true;
}

inline int8_t axis_clamp(int v) { return (int8_t)(v > 127 ? 127 : v < -128 ? -128 : v); }

inline void shape_stick(const PadShape& s, int which, bool modifier, int8_t& x, int8_t& y) {
  const PadShape::Stick& t = s.stick[which];
  if (t.gate.on) {
    float fx = x / 127.0f - t.gate.cx, fy = y / 127.0f - t.gate.cy;
    const float a = std::atan2(fy, fx), e = gate_edge(t.gate, a);
    const float k = octagon(a) / (e > 0.2f ? e : 0.2f);
    fx *= k; fy *= k;
    const float n = std::sqrt(fx * fx + fy * fy);
    if (n > 1) { fx /= n; fy /= n; }
    if (n * 100 < t.dead) { x = y = 0; }
    else { x = axis_clamp((int)std::lround(fx * kGateUnits)); y = axis_clamp((int)std::lround(fy * kGateUnits)); }
  } else if (t.dead > 0) {
    Deadzone dz{};
    dz.main = (t.dead * 127 + 50) / 100;
    apply_deadzone(dz, x, y, false);
  }
  if (t.range < 100) {
    Deadzone dz{};
    dz.radius_main = t.range;
    apply_stick_radius(dz, x, y, false);
  }
  if (modifier && which == 0) {   // of the game's full push, 80: what lies past it is cut first, as the game cuts it
    const float n = std::sqrt((float)x * x + (float)y * y), k = (n > 80 ? 80 / n : 1.0f) * s.push / 100;
    x = (int8_t)std::lround(x * k); y = (int8_t)std::lround(y * k);
  }
}

// The sticks and the triggers' own settings, after the family's bindings gave the buttons and the travel. `analog_l` and
// `analog_r`: the bits of a mask that name the pad's triggers (0: it has none).
inline void pad_shape(const PadBindings& b, const PadShape& s, const PadRaw& in, uint32_t analog_l, uint32_t analog_r,
                      uint32_t& actions, PadState& pad) {
  auto mask = [&](BindAction a) { return b.mask[(size_t)a]; };
  auto way = [&](BindAction a) { return push_of(mask(a), in, analog_l, analog_r); };
  for (int i = 0; i < (int)BindAction::Count; ++i)   // a stick's direction on a button
    if (!is_stick_action(i) && !is_cstick_action(i) && !is_analog_action(i) && stick_way_pressed(b.mask[i], b.level[i], in)) {
      actions |= 1u << i;
      pad.button |= kActionPadBit[i];
    }
  pad.stick_x = axis_clamp(way(BindAction::SRight) - way(BindAction::SLeft));
  pad.stick_y = axis_clamp(way(BindAction::SUp) - way(BindAction::SDown));
  pad.sub_x = axis_clamp(way(BindAction::CRight) - way(BindAction::CLeft));
  pad.sub_y = axis_clamp(way(BindAction::CUp) - way(BindAction::CDown));
  shape_stick(s, 0, (actions >> (int)BindAction::StickMod) & 1, pad.stick_x, pad.stick_y);
  shape_stick(s, 1, false, pad.sub_x, pad.sub_y);
  static constexpr BindAction kLight[2] = {BindAction::LAnalog, BindAction::RAnalog}, kFull[2] = {BindAction::L, BindAction::R};
  for (int side = 0; side < 2; ++side) {
    const uint32_t light = mask(kLight[side]), travels = light & (analog_l | analog_r | kPadStickBits);
    const uint16_t click = kActionPadBit[(size_t)kFull[side]];
    uint8_t& v = side ? pad.trig_r : pad.trig_l;
    if (light & kPadStickBits) { const int w = way_travel(stick_way(light, in)); if (w > v) v = (uint8_t)w; }
    if (travels) {
      if (s.trig[side].start > 0 && v < percent_level(s.trig[side].start)) v = 0;
      if (s.trig[side].top < 100) {   // a light shield only: the same trigger never clicks
        if (mask(kFull[side]) & travels) { pad.button &= (uint16_t)~click; actions &= ~(1u << (int)kFull[side]); }
        const int top = percent_level(s.trig[side].top);
        if (v > top) v = (uint8_t)top;
      }
    }
    if ((pad.button & click) && (!v || s.trig[side].start > 0 || s.trig[side].top < 100)) v = 255;
  }
}

// ---- remapping, by the controller ruleset (github.com/CarVac/MeleeConchRuleset): one button does one thing and one thing has
// one button, so a button already used trades places. A trigger's light and full press stay together; a trigger on another job
// is a plain button. A light press can have a button of its own, but only one that does nothing else.
struct Placed { bool done = false; int other = -1; };   // other: what traded places, or, not done, what has the button
template <class M> Placed pad_place(M (&mask)[(size_t)BindAction::Count], int act, uint32_t input, uint32_t analog) {
  const M source = (M)input;
  constexpr int L = (int)BindAction::L, R = (int)BindAction::R, LA = (int)BindAction::LAnalog, RA = (int)BindAction::RAnalog;
  auto travels = [&](M m) { return ((uint32_t)m & analog) != 0; };
  const bool light = act == LA || act == RA;
  if (light && travels(source)) act = act == LA ? L : R;
  int has = -1;
  for (int a = 0; a < (int)BindAction::Count; ++a)
    if (a != act && a != LA && a != RA && mask[a] == source) { has = a; break; }
  if (light && !travels(source)) {
    if (has >= 0) return {false, has};
    const int other = act == LA ? RA : LA;
    if (mask[other] == source) mask[other] = 0;
    mask[act] = source;
    return {true, -1};
  }
  const M old = mask[act];
  mask[act] = source;
  if (has >= 0) mask[has] = old;
  for (int side = 0; side < 2; ++side) {
    const int full = side ? R : L, part = side ? RA : LA;
    if (travels(mask[full])) mask[part] = mask[full];
    else if (travels(mask[part]) || mask[part] == source) mask[part] = 0;
  }
  return {true, has};
}

}  // namespace host
