// The controllers themselves, whether or not they play as a port, for the pages that set them up (Options > Controllers, the
// launcher's Controls page): what each one reads, who sits where, and one press or push listened for. window.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include "host.h"
#include "input_bindings.h"
#include "pad_shape.h"

namespace host {

struct DeviceNow {
  bool here = false;      // plugged in
  PadRaw raw;             // as it reads itself: a trigger counts as a button of raw.buttons when it is half way in
  PadState pad{};         // as the game would read it, with its mapping and settings
  uint32_t actions = 0;   // what it presses, a bit for each BindAction
  bool muted = false;     // the game doesn't see that now: its press only took a port, or is being listened for
};
using DeviceTable = DeviceNow[kDeviceKinds][4];

// Each controller's own settings, beside its bindings. Only Xbox, PlayStation and Switch controllers have any.
extern PadShape g_pad_shapes[kDeviceKinds][4];
// The bits of a kind's bindings that are triggers with travel (0: it has none).
uint32_t analog_inputs(DeviceKind kind);

// What the game's last read of the controllers found, and who played as which port then.
void input_devices(DeviceTable& out, std::array<PortSource, 4>& ports);
// Changes bindings or settings while nothing reads them (other threads read controllers too).
void input_edit(const std::function<void()>& change);

// Seats (port_seats.h).
void input_seat(PortSource device, int port);   // port 4: in none
void input_hold_seats(bool hold);               // a controller is being carried on the Ports page: nobody gets or loses a port
void input_set_match(bool running);             // the same while a match runs
PortSource input_take_asking();                 // a button pressed on a controller with all four ports taken; once
uint32_t input_presses(PortSource& last);       // the controller that pressed a button last, and how many presses there were
void input_mute(PortSource device);             // the game doesn't see it until all its buttons are let go

// Listens to one controller for the next input: a button, a trigger, or (a pad's sticks) one direction. While it waits, the
// game sees nothing of that controller. 0 waiting, 1 got it, -1 Escape.
void input_begin_capture(PortSource device);
int input_poll_capture(uint32_t& input);
void input_cancel_capture();

void input_hold_shortcuts(bool hold);   // the menu and clip buttons do nothing (they are being chosen or tried)

}  // namespace host
