// The controllers' settings lines (app/controls.cpp): what is saved comes back, and files from before 2026-12-24 keep playing as
// they did.
// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include "controls.h"
#include "input_devices.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failures; } } while (0)

// The input system's side (window.cpp), without a window.
namespace host {
KeyBindings g_key_bindings = default_key_bindings();
std::array<PadBindings, 4> g_pad_bindings = default_pad_bindings(), g_ds4_bindings = default_ds4_bindings(), g_swpro_bindings = default_swpro_bindings();
std::array<GCBindings, 4> g_gc_bindings = default_gc_bindings();
std::array<HidBindings, 4> g_hid_bindings = default_hid_bindings();
PadShape g_pad_shapes[kDeviceKinds][4];
std::array<PortSource, 4> g_port_sources{};
void input_edit(const std::function<void()>& change) { change(); }
void input_devices(DeviceTable&, std::array<PortSource, 4>&) {}
void input_seat(PortSource, int) {}
uint32_t analog_inputs(DeviceKind k) { return k == DeviceKind::XInputPad ? kXInputBindLT | kXInputBindRT : k == DeviceKind::DS4Pad ? DS4_L2 | DS4_R2 : 0; }
}  // namespace host

using namespace host;
namespace {
constexpr int A = (int)BindAction::A, B = (int)BindAction::B, Z = (int)BindAction::Z, L = (int)BindAction::L, R = (int)BindAction::R;
app::Settings file(std::vector<std::pair<std::string, std::string>> lines) { app::Settings s; s.controls = std::move(lines); return s; }
}  // namespace

int main() {
  app::apply_controls(file({}));
  CHECK(app::store_controls().size() == 1);   // the format's line only
  const PortSource xbox{DeviceKind::XInputPad, 1}, ps{DeviceKind::DS4Pad, 0}, keys{DeviceKind::Keyboard, 0};

  // Saved and read again.
  CHECK(app::binding_place(xbox, Z, PAD_IN_RS_DOWN).done);
  app::level_set(xbox, Z, 77);
  PadShape& s = g_pad_shapes[(int)DeviceKind::XInputPad][1];
  s.stick[1].dead = 12; s.push = 60; s.trig[1].top = 40;
  s.stick[0].gate.on = true; s.stick[0].gate.cx = 0.0123f;
  for (int i = 0; i < kGateWays; ++i) s.stick[0].gate.edge[i] = 0.7f + i / 200.0f;
  const auto lines = app::store_controls();
  app::apply_controls(file({}));
  CHECK(app::store_controls().size() == 1);
  app::apply_controls(file(lines));
  CHECK(app::store_controls() == lines);
  CHECK(app::binding_get(xbox, Z) == PAD_IN_RS_DOWN && app::level_get(xbox, Z) == 77 && s.trig[1].top == 40 && s.stick[0].gate.on);
  app::bindings_reset(xbox);
  CHECK(app::store_controls().size() == 1);

  // A gate with a hole in it, or numbers out of range, isn't taken.
  app::apply_controls(file({{"bind.format", "2"}, {"bind.xbox1.Gate0", "0,0,5000,9000"}, {"bind.xbox1.Feel", "99,1,0,100,50,0,100,0,100"}}));
  CHECK(!g_pad_shapes[(int)DeviceKind::XInputPad][0].stick[0].gate.on && g_pad_shapes[(int)DeviceKind::XInputPad][0].stick[0].dead == 50);

  // From before: a changed device keeps the rest of the defaults it had; one never touched gets today's.
  app::apply_controls(file({{"port1", "ps 0"}, {"bind.ps1.A", "0x40"}, {"bind.keyboard.A", "0x4D"}}));
  CHECK(app::binding_get(ps, A) == 0x40 && app::binding_get(ps, B) == DS4_CIRCLE && app::binding_get(ps, Z) == DS4_R2 && app::level_get(ps, Z) == kPlayStationTriggerPress);
  CHECK(app::binding_get(ps, L) == (DS4_L1 | DS4_L2) && app::binding_get(ps, R) == (DS4_R1 | DS4_R2));
  CHECK(app::binding_get({DeviceKind::DS4Pad, 1}, B) == DS4_SQUARE);
  CHECK(app::binding_get(keys, A) == 'M' && app::binding_get(keys, B) == 'X');
  CHECK(app::binding_get(keys, (int)BindAction::ModX) == VK_SHIFT && app::binding_get(keys, (int)BindAction::StickMod) == 0);
  // And once saved it stays so.
  const auto moved = app::store_controls();
  app::apply_controls(file(moved));
  CHECK(app::store_controls() == moved && app::binding_get(ps, L) == (DS4_L1 | DS4_L2));
  if (g_failures) return 1;
  std::puts("controls: ok");
  return 0;
}
