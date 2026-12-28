// Which controller plays as which port, first come, first served (docs/controllers-menu-mockup-2026-12-24.md, "Ports").
// A GameCube controller is known as soon as it is plugged in, so it takes the lowest free port by itself, before any other
// kind; every other kind takes one when a button is pressed on it, and that press does nothing else. Unplugged, its port is
// free again, but not during a match: there everyone keeps the port they had. Given out anew each time the program starts.
// No devices are read here (tests/port_seats_test.cpp).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>

namespace host {

// The order is the settings file's and every switch's: appended to, never changed.
enum class DeviceKind : uint8_t { None, Keyboard, XInputPad, DS4Pad, GCAdapter, SwitchPro, HidPad };
inline constexpr int kDeviceKinds = 7;
struct PortSource {
  DeviceKind kind = DeviceKind::None;
  int index = 0;   // which of its kind (0 to 3); 0 for the keyboard
};
inline bool operator==(const PortSource& a, const PortSource& b) {
  return a.kind == b.kind && (a.index == b.index || a.kind == DeviceKind::None || a.kind == DeviceKind::Keyboard);
}
inline bool operator!=(const PortSource& a, const PortSource& b) { return !(a == b); }

struct SeatInput {   // of one device, now
  bool here = false;   // plugged in
  bool held = false;   // any of its buttons is down (a stick doesn't count; for the keyboard, a key that does something)
  bool wants = true;   // its press takes a port
};

class PortSeats {
 public:
  using Devices = SeatInput[kDeviceKinds][4];

  // One reading. in_match: nobody gets a port or loses one. hold: the Ports page has a controller in its hand.
  void step(std::array<PortSource, 4>& ports, const Devices& now, bool in_match, bool hold) {
    for (int k = 1; k < kDeviceKinds; ++k)
      for (int i = 0; i < 4; ++i) {
        Device& d = at_[k][i];
        d.pressed = now[k][i].here && now[k][i].held && !d.held;
        d.held = now[k][i].here && now[k][i].held;
        if (!d.held) d.mute = false;
        if (!now[k][i].here) d.by_hand = false;
      }
    if (in_match || hold) return;
    for (PortSource& p : ports)
      if (p.kind != DeviceKind::None && !now[(int)p.kind][p.index & 3].here) p = {};
    for (int i = 0; i < 4; ++i)
      if (now[(int)DeviceKind::GCAdapter][i].here && !at_[(int)DeviceKind::GCAdapter][i].by_hand) take(ports, {DeviceKind::GCAdapter, i}, false);
    for (int k = 1; k < kDeviceKinds; ++k)
      for (int i = 0; i < 4; ++i)
        if (at_[k][i].pressed && now[k][i].wants && port_of(ports, {(DeviceKind)k, i}) < 0 && !take(ports, {(DeviceKind)k, i}, true)) {
          asks_ = {(DeviceKind)k, i};
          at_[k][i].mute = true;
        }
  }

  // Put by hand (the Ports page, the launcher): what stood there goes where this one came from. port 4 or more: in none.
  void put(std::array<PortSource, 4>& ports, PortSource d, int port) {
    const int from = port_of(ports, d);
    Device& s = of(d);
    if (port < 0 || port > 3) {
      if (from >= 0) ports[from] = {};
      s.by_hand = true;   // a GameCube controller put aside waits for a button, like the others
      return;
    }
    s.by_hand = false;
    const PortSource was = ports[port];
    if (from >= 0) ports[from] = was;
    else if (was.kind != DeviceKind::None) of(was).by_hand = true;   // replaced: it doesn't take the next free port by itself
    ports[port] = d;
  }

  static int port_of(const std::array<PortSource, 4>& ports, PortSource d) {
    for (int p = 0; p < 4; ++p) if (d.kind != DeviceKind::None && ports[p] == d) return p;
    return -1;
  }
  bool muted(PortSource d) const { return d.kind != DeviceKind::None && at_[(int)d.kind][d.index & 3].mute; }
  void mute(PortSource d) { if (d.kind != DeviceKind::None) of(d).mute = true; }   // until all its buttons are let go
  bool pressed(PortSource d) const { return d.kind != DeviceKind::None && at_[(int)d.kind][d.index & 3].pressed; }
  // The controller that pressed a button while all four ports were taken; asked for once.
  PortSource take_asking() { const PortSource d = asks_; asks_ = {}; return d; }

 private:
  struct Device { bool held = false, pressed = false, mute = false, by_hand = false; };
  Device at_[kDeviceKinds][4];
  PortSource asks_;
  Device& of(PortSource d) { return at_[(int)d.kind][d.index & 3]; }
  bool take(std::array<PortSource, 4>& ports, PortSource d, bool by_press) {
    if (port_of(ports, d) >= 0) return true;
    for (PortSource& p : ports)
      if (p.kind == DeviceKind::None) { p = d; of(d).by_hand = false; if (by_press) of(d).mute = true; return true; }
    return false;
  }
};

}  // namespace host
