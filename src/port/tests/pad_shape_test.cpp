// What a player set for a controller, and remapping by the controller ruleset (runtime/host/pad_shape.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "host.h"
#include "input_bindings.h"
#include "pad_shape.h"

using namespace host;
static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failures; } } while (0)

namespace {
constexpr uint32_t LT = kXInputBindLT, RT = kXInputBindRT;
constexpr int A = (int)BindAction::A, B = (int)BindAction::B, Z = (int)BindAction::Z, L = (int)BindAction::L, R = (int)BindAction::R,
              LA = (int)BindAction::LAnalog, RA = (int)BindAction::RAnalog, SUp = (int)BindAction::SUp, CUp = (int)BindAction::CUp,
              Mod = (int)BindAction::StickMod;
constexpr uint32_t XA = XINPUT_GAMEPAD_A, XRB = XINPUT_GAMEPAD_RIGHT_SHOULDER, XLB = XINPUT_GAMEPAD_LEFT_SHOULDER;

PadState read(const PadBindings& b, const PadShape& s, PadRaw in) {   // as window.cpp reads an Xbox pad
  PadState p{};
  uint32_t actions = xinput_apply_bindings(b, (uint16_t)in.buttons, in.left, in.right, kDefaultTriggerClick, kDefaultTriggerClick, p);
  pad_shape(b, s, in, LT, RT, actions, p);
  return p;
}
PadRaw stick(int x, int y) { PadRaw r; r.lx = (int8_t)x; r.ly = (int8_t)y; return r; }
PadRaw trigger(int left) { PadRaw r; r.left = (uint8_t)left; return r; }
}  // namespace

int main() {
  const PadBindings own = default_pad_bindings()[0];
  const uint16_t kL = kActionPadBit[L];
  // Nothing set: every value as the pad gave it.
  int bad = 0;
  for (int x = -128; x < 128; ++x) for (int y = -128; y < 128; ++y) {
    PadRaw in = stick(x, y); in.rx = (int8_t)y; in.ry = (int8_t)x;
    const PadState p = read(own, {}, in);
    bad += p.stick_x != x || p.stick_y != y || p.sub_x != y || p.sub_y != x || p.button;
  }
  CHECK(bad == 0);
  for (int v = 0; v < 256; ++v) {
    const PadState p = read(own, {}, trigger(v));
    bad += p.trig_l != v || p.button != (v > 200 ? kL : 0);
  }
  CHECK(bad == 0);

  {   // a dead zone cuts and doesn't stretch; a range ends the stick early; a modifier is half of Melee's full push
    PadShape s; s.stick[0].dead = 20;   // 25 of 127
    CHECK(read(own, s, stick(24, 0)).stick_x == 0 && read(own, s, stick(26, 0)).stick_x == 26);
    s = {}; s.stick[0].range = 50;
    CHECK(read(own, s, stick(120, -60)).stick_x == 60 && read(own, s, stick(120, -60)).stick_y == -30);
    PadBindings b = own; b.mask[Mod] = XLB;
    PadRaw in = stick(127, 0); in.buttons = XLB; in.rx = 100;
    CHECK(read(b, {}, in).stick_x == 40 && read(b, {}, in).sub_x == 100);
    in.lx = 60;
    CHECK(read(b, {}, in).stick_x == 30);
  }
  {   // a calibrated stick: off its middle and short on one side, it reaches the edge everywhere and rests at 0
    StickGate g; g.cx = 0.05f; g.cy = -0.04f;
    auto reach = [](float a) { return 0.8f + 0.1f * std::cos(a); };
    float px = 0, py = 0;
    for (int i = 0; i <= 24; ++i) {   // rolled quickly: 24 readings a turn, fewer than the ways
      const float a = i * 6.2831853f / 24, x = reach(a) * std::cos(a), y = reach(a) * std::sin(a);
      if (i) gate_measure(g, px, py, x, y);
      px = x; py = y;
    }
    CHECK(gate_closed(g));
    g.on = true;
    PadShape s; s.stick[0].gate = g;
    CHECK(std::abs(read(own, s, stick(6, -5)).stick_x) <= 1 && std::abs(read(own, s, stick(6, -5)).stick_y) <= 1);
    for (int i = 0; i < 64; ++i) {
      const float a = i * 6.2831853f / 64;
      const PadState p = read(own, s, stick((int)std::lround((g.cx + reach(a) * std::cos(a)) * 127), (int)std::lround((g.cy + reach(a) * std::sin(a)) * 127)));
      const double n = std::hypot((double)p.stick_x, (double)p.stick_y);
      if (n < 86 || n > 97) { std::printf("way %d: %d %d is %.1f\n", i, p.stick_x, p.stick_y, n); ++g_failures; }
    }
    StickGate open = g; open.edge[7] = 0;
    CHECK(!gate_closed(open));
  }
  {   // triggers: starts late, clicks sooner, or only ever a light shield
    PadShape s; s.trig[0].start = 30;   // 77
    CHECK(read(own, s, trigger(76)).trig_l == 0 && read(own, s, trigger(77)).trig_l == 77);
    PadBindings b = own; b.level[L] = (uint8_t)press_level(50);
    CHECK(read(b, {}, trigger(127)).button == 0 && read(b, {}, trigger(128)).button == kL);
    s = {}; s.trig[0].top = 40;   // 102
    CHECK(read(own, s, trigger(255)).trig_l == 102 && read(own, s, trigger(255)).button == 0 && read(own, s, trigger(60)).trig_l == 60);
    b = own; b.mask[L] = XLB;     // the click on a button of its own still clicks
    PadRaw in = trigger(255); in.buttons = XLB;
    CHECK(read(b, s, in).button == kL && read(b, s, in).trig_l == 255);
    b = own; b.mask[LA] = XLB; b.mask[L] = 0; b.level[LA] = (uint8_t)percent_level(39);
    in = {}; in.buttons = XLB;
    CHECK(read(b, {}, in).trig_l == 99 && read(b, {}, in).button == 0);
  }
  {   // a direction on a button, a trigger and a button on a direction
    PadBindings b = own;
    b.mask[A] = PAD_IN_RS_DOWN; b.mask[CUp] = RT; b.mask[SUp] = XA;
    PadRaw in; in.ry = -100;
    CHECK(read(b, {}, in).button == 0);        // at the default depth, 78%
    in.ry = -101;
    CHECK(read(b, {}, in).button == kActionPadBit[A]);
    in = {}; in.right = 255; in.buttons = XA;
    CHECK(read(b, {}, in).sub_y == 127 && read(b, {}, in).stick_y == 127);
    b = own; b.mask[L] = PAD_IN_RS_UP; b.mask[LA] = 0;
    in = {}; in.ry = 127;
    CHECK(read(b, {}, in).button == kL && read(b, {}, in).trig_l == 255);
  }
  for (int pct = 5; pct <= 100; ++pct) { const int v = press_level(pct); CHECK(v * 100 < pct * 255 && (v + 1) * 100 >= pct * 255); }
  CHECK(press_level(78) == 198 && level_percent(200) == 78 && level_percent(100) == 39);

  {   // the controller ruleset
    PadBindings b = own;
    Placed p = pad_place(b.mask, A, XINPUT_GAMEPAD_B, LT | RT);          // used: they trade places
    CHECK(p.done && p.other == B && b.mask[A] == XINPUT_GAMEPAD_B && b.mask[B] == XA);
    p = pad_place(b.mask, A, XLB, LT | RT);                               // free: just taken
    CHECK(p.done && p.other == -1 && b.mask[A] == XLB);
    b = own;
    p = pad_place(b.mask, Z, LT, LT | RT);                                // a trigger on another job is a plain button
    CHECK(p.done && p.other == L && b.mask[Z] == LT && b.mask[L] == XRB && b.mask[LA] == 0 && b.mask[RA] == RT);
    p = pad_place(b.mask, LA, LT, LT | RT);                               // and back: light and full press come together
    CHECK(p.done && p.other == Z && std::memcmp(b.mask, own.mask, sizeof own.mask) == 0);
    p = pad_place(b.mask, LA, XA, LT | RT);                               // a light press of its own needs a free button
    CHECK(!p.done && p.other == A && std::memcmp(b.mask, own.mask, sizeof own.mask) == 0);
    p = pad_place(b.mask, LA, XLB, LT | RT);
    CHECK(p.done && b.mask[LA] == XLB && b.mask[L] == LT);
    p = pad_place(b.mask, RA, XLB, LT | RT);                              // one button isn't both light presses
    CHECK(p.done && b.mask[RA] == XLB && b.mask[LA] == 0);
    p = pad_place(b.mask, SUp, PAD_IN_RS_UP, LT | RT);                    // sticks trade places like buttons
    CHECK(p.done && p.other == CUp && b.mask[CUp] == PAD_IN_LS_UP);
  }
  if (g_failures) return 1;
  std::puts("pad shape: ok");
  return 0;
}
