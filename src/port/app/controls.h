// The controllers' settings: how each device's inputs map to the GameCube controller (runtime/host/input_bindings.h) and what
// was set for its sticks and triggers (pad_shape.h), kept in settings.ini as bind.<device>.<action> lines, and named for the
// menus. Which device plays as which port isn't kept: first come, first served (runtime/host/port_seats.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "host.h"   // PadState, which input_bindings.h uses
#include "input_bindings.h"
#include "pad_shape.h"
#include "settings.h"

namespace app {

// Applies the settings' controller lines to the input system. Before the window opens.
void apply_controls(const Settings& settings);
// What differs from the defaults now, as settings lines.
std::vector<std::pair<std::string, std::string>> store_controls();

// Every source a port can take, in the order the Controls page offers them.
std::vector<host::PortSource> port_choices();
std::string source_name(const host::PortSource& source);
bool source_connected(const host::PortSource& source);
void set_port_source(int port, const host::PortSource& source);

bool has_feel(host::DeviceKind kind);   // Xbox, PlayStation, Switch: sticks and triggers of their own to set (pad_shape.h)
// The actions a kind of device has inputs for. A GameCube controller's sticks are its own; a box makes its own too, but one
// that sends plain buttons gets everything, as the keyboard does.
std::vector<int> bindable_actions(host::DeviceKind kind);
const char* action_name(int action);
uint32_t binding_get(const host::PortSource& device, int action);
int level_get(const host::PortSource& device, int action);   // how deep an input counts as pressed; 0: the default
void level_set(const host::PortSource& device, int action, int level);
// Gives an input to an action by the controller ruleset (host::pad_place): one that is already used trades places.
host::Placed binding_place(const host::PortSource& device, int action, uint32_t input);
void bindings_reset(const host::PortSource& device);   // its sticks' and triggers' settings too
// The name of a bound input ("A", "RT", "Shift", "Button 5"), "None" when unbound.
std::string input_name(host::DeviceKind device, uint32_t value);
// The same in capitals and short, for Melee's block letters ("LS UP", "D-LEFT", "SPACE"): one input, "" when unbound.
std::string input_label(host::DeviceKind device, uint32_t value);

}  // namespace app
