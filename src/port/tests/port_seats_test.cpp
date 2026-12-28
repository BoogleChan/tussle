// Which controller plays as which port (runtime/host/port_seats.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include "port_seats.h"

using namespace host;
static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failures; } } while (0)

namespace {
constexpr DeviceKind GC = DeviceKind::GCAdapter, XB = DeviceKind::XInputPad, KB = DeviceKind::Keyboard;
struct Room {
  PortSeats seats;
  std::array<PortSource, 4> ports{};
  SeatInput now[kDeviceKinds][4]{};
  bool match = false, hold = false;
  void step() { seats.step(ports, now, match, hold); }
  SeatInput& at(DeviceKind k, int i) { return now[(int)k][i]; }
  void press(DeviceKind k, int i) { at(k, i).held = true; step(); at(k, i).held = false; step(); }
  bool is(int p, DeviceKind k, int i = 0) const { return ports[(size_t)p] == PortSource{k, i}; }
  bool free(int p) const { return ports[(size_t)p].kind == DeviceKind::None; }
};
}  // namespace

int main() {
  {   // GameCube controllers by themselves, in the order of their sockets; the others when they press
    Room r;
    r.at(KB, 0).here = r.at(XB, 0).here = r.at(GC, 2).here = r.at(GC, 0).here = true;
    r.step();
    CHECK(r.is(0, GC, 0) && r.is(1, GC, 2) && r.free(2) && r.free(3));
    r.at(XB, 0).held = true;
    r.step();
    CHECK(r.is(2, XB, 0) && r.seats.muted({XB, 0}));   // the press that took it does nothing else
    r.step();
    CHECK(r.seats.muted({XB, 0}));
    r.at(XB, 0).held = false;
    r.step();
    CHECK(!r.seats.muted({XB, 0}) && r.is(2, XB, 0));
    // unplugged: free at once, and the others stay where they are
    r.at(GC, 0).here = false;
    r.step();
    CHECK(r.free(0) && r.is(1, GC, 2) && r.is(2, XB, 0));
    r.press(KB, 0);
    CHECK(r.is(0, KB));
  }
  {   // a GameCube controller waiting for a port gets the next free one; all four taken: it asks
    Room r;
    for (int i = 0; i < 4; ++i) { r.at(XB, i).here = true; r.step(); r.press(XB, i); }
    r.at(GC, 0).here = true;
    r.step();
    CHECK(PortSeats::port_of(r.ports, {GC, 0}) < 0 && r.seats.take_asking().kind == DeviceKind::None);
    r.press(GC, 0);
    CHECK((r.seats.take_asking() == PortSource{GC, 0}));
    CHECK(r.seats.take_asking().kind == DeviceKind::None);
    r.at(XB, 1).here = false;
    r.step();
    CHECK(r.is(1, GC, 0));
  }
  {   // during a match nobody gets a port or loses one
    Room r;
    r.at(GC, 0).here = true;
    r.step();
    r.match = true;
    r.at(GC, 0).here = false; r.at(GC, 1).here = true; r.at(XB, 0).here = true;
    r.press(XB, 0);
    CHECK(r.is(0, GC, 0) && r.free(1));
    r.at(GC, 0).here = true;   // plugged in again: it plays on
    r.step();
    CHECK(r.is(0, GC, 0));
    r.at(GC, 0).here = false;
    r.match = false;
    r.step();
    CHECK(r.is(0, GC, 1) && r.free(1));
  }
  {   // by hand: they trade places; put aside, a GameCube controller waits for a button
    Room r;
    r.at(GC, 0).here = r.at(GC, 1).here = r.at(XB, 0).here = true;
    r.step();
    r.seats.put(r.ports, {GC, 0}, 3);
    CHECK(r.is(3, GC, 0) && r.free(0));
    r.seats.put(r.ports, {GC, 0}, 1);
    CHECK(r.is(1, GC, 0) && r.is(3, GC, 1));
    r.seats.put(r.ports, {GC, 0}, 4);
    r.step();
    CHECK(PortSeats::port_of(r.ports, {GC, 0}) < 0);
    r.press(GC, 0);
    CHECK(r.is(0, GC, 0));
    r.seats.put(r.ports, {XB, 0}, 0);   // replaced: put aside too
    r.step();
    CHECK(r.is(0, XB, 0) && PortSeats::port_of(r.ports, {GC, 0}) < 0);
    r.at(GC, 0).here = false; r.step(); r.at(GC, 0).here = true; r.step();   // plugged in again: like a new one
    CHECK(r.is(1, GC, 0));
  }
  {   // carried on the Ports page: nothing moves; and a press that may not take a port doesn't
    Room r;
    r.at(XB, 0).here = true;
    r.hold = true;
    r.press(XB, 0);
    CHECK(r.free(0));
    r.hold = false;
    r.at(XB, 0).wants = false;
    r.press(XB, 0);
    CHECK(r.free(0));
  }
  if (g_failures) return 1;
  std::puts("port seats: ok");
  return 0;
}
