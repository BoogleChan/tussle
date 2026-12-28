// SPDX-License-Identifier: GPL-2.0-or-later
#include "controls.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>

#include "input_devices.h"

namespace app {

namespace {
using host::BindAction;
using host::PortSource;
using host::DeviceKind;
constexpr int kActions = (int)BindAction::Count;

const char* const kActionNames[kActions] = {
    "A", "B", "X", "Y", "Z", "Start", "L", "R", "DUp", "DDown", "DLeft", "DRight",
    "CUp", "CDown", "CLeft", "CRight", "SUp", "SDown", "SLeft", "SRight", "LAnalog", "RAnalog",
    "ModX", "ModY", "LightShield", "MidShield", "StickMod"};
// How the Controls page shows them.
const char* const kActionLabels[kActions] = {
    "A", "B", "X", "Y", "Z", "Start", "L (click)", "R (click)", "D-pad up", "D-pad down", "D-pad left", "D-pad right",
    "C-stick up", "C-stick down", "C-stick left", "C-stick right", "Stick up", "Stick down", "Stick left", "Stick right",
    "L (light press)", "R (light press)", "Mod X", "Mod Y", "Light shield", "Mid shield", "Walk modifier"};
static_assert(sizeof kActionNames / sizeof kActionNames[0] == kActions, "one name per action");

struct Device { const char* tag; DeviceKind kind; int count; };
const Device kDevices[] = {
    {"keyboard", DeviceKind::Keyboard, 1}, {"gc", DeviceKind::GCAdapter, 4}, {"xbox", DeviceKind::XInputPad, 4},
    {"ps", DeviceKind::DS4Pad, 4}, {"switch", DeviceKind::SwitchPro, 4}, {"box", DeviceKind::HidPad, 4}};

// The keyboard's defaults are places on it (a box's buttons under the fingers): the keys there on the layout in use.
const host::KeyBindings& default_keys() {
  static const host::KeyBindings keys = [] {
    host::KeyBindings k = host::default_key_bindings();
    static constexpr struct { int us; UINT scan; } kPlaces[] = {
        {'2', 0x03}, {'3', 0x04}, {'4', 0x05}, {'7', 0x08}, {'9', 0x0A}, {'0', 0x0B}, {VK_OEM_MINUS, 0x0C}, {VK_OEM_PLUS, 0x0D},
        {'Q', 0x10}, {'O', 0x18}, {'P', 0x19}, {VK_OEM_4, 0x1A}, {VK_OEM_6, 0x1B}, {'K', 0x25}, {'V', 0x2F}, {'B', 0x30},
        {'N', 0x31}, {'M', 0x32}, {VK_OEM_COMMA, 0x33}};
    for (int& vk : k.vk)
      for (const auto& p : kPlaces)
        if (vk == p.us) {
          if (const UINT here = MapVirtualKeyW(p.scan, MAPVK_VSC_TO_VK)) vk = (int)here;
          break;
        }
    return k;
  }();
  return keys;
}

// A device's table of inputs and levels, whatever its type.
template <class F> void with_table(PortSource d, F f) {
  const int i = d.index & 3;
  switch (d.kind) {
    case DeviceKind::Keyboard: f(host::g_key_bindings.vk, host::g_key_bindings.level); break;
    case DeviceKind::XInputPad: f(host::g_pad_bindings[i].mask, host::g_pad_bindings[i].level); break;
    case DeviceKind::GCAdapter: f(host::g_gc_bindings[i].mask, host::g_gc_bindings[i].level); break;
    case DeviceKind::DS4Pad: f(host::g_ds4_bindings[i].mask, host::g_ds4_bindings[i].level); break;
    case DeviceKind::SwitchPro: f(host::g_swpro_bindings[i].mask, host::g_swpro_bindings[i].level); break;
    case DeviceKind::HidPad: f(host::g_hid_bindings[i].mask, host::g_hid_bindings[i].level); break;
    default: break;
  }
}
uint32_t default_binding(PortSource d, int action) {
  switch (d.kind) {
    case DeviceKind::Keyboard: return (uint32_t)default_keys().vk[action];
    case DeviceKind::XInputPad: return host::default_pad_bindings()[d.index].mask[action];
    case DeviceKind::GCAdapter: return host::default_gc_bindings()[d.index].mask[action];
    case DeviceKind::DS4Pad: return host::default_ds4_bindings()[d.index].mask[action];
    case DeviceKind::SwitchPro: return host::default_swpro_bindings()[d.index].mask[action];
    case DeviceKind::HidPad: return host::default_hid_bindings()[d.index].mask[action];
    default: return 0;
  }
}
void put(PortSource d, int action, uint32_t value, int level) {
  with_table(d, [&](auto& in, uint8_t* lv) {
    in[action] = (std::remove_reference_t<decltype(in[0])>)value;
    lv[action] = (uint8_t)level;
  });
}
void reset(PortSource d) {
  for (int a = 0; a < kActions; ++a) put(d, a, default_binding(d, a), 0);
  host::g_pad_shapes[(int)d.kind][d.index & 3] = {};
}

// ---- a pad's own settings (host::PadShape): bind.<device>.Feel, .Gate0 and .Gate1
std::string feel_text(const host::PadShape& s) {
  char t[96];
  std::snprintf(t, sizeof t, "%d,%d,%d,%d,%d,%d,%d,%d,%d", s.stick[0].dead, s.stick[0].range, s.stick[1].dead, s.stick[1].range, s.push,
                s.trig[0].start, s.trig[0].top, s.trig[1].start, s.trig[1].top);
  return t;
}
bool numbers(const char* p, int* out, int count) {
  for (int i = 0; i < count; ++i) {
    char* end = nullptr;
    out[i] = (int)std::strtol(p, &end, 10);
    if (end == p || (i + 1 < count && *end != ',')) return false;
    p = end + 1;
  }
  return true;
}
void feel_read(host::PadShape& s, const std::string& text) {
  int v[9];
  if (!numbers(text.c_str(), v, 9)) return;
  for (int i = 0; i < 2; ++i) {
    s.stick[i].dead = std::clamp(v[i * 2], 0, 50);
    s.stick[i].range = std::clamp(v[i * 2 + 1], 50, 100);
    s.trig[i].start = std::clamp(v[5 + i * 2], 0, 60);
    s.trig[i].top = std::clamp(v[6 + i * 2], 20, 100);
  }
  s.push = std::clamp(v[4], 5, 95);
}
std::string gate_text(const host::StickGate& g) {
  std::string t = std::to_string(std::lround(g.cx * 10000)) + "," + std::to_string(std::lround(g.cy * 10000));
  for (float e : g.edge) t += "," + std::to_string(std::lround(e * 10000));
  return t;
}
void gate_read(host::StickGate& g, const std::string& text) {
  int v[2 + host::kGateWays];
  if (!numbers(text.c_str(), v, 2 + host::kGateWays)) return;
  host::StickGate n;
  n.on = true;
  n.cx = v[0] / 10000.0f; n.cy = v[1] / 10000.0f;
  for (int i = 0; i < host::kGateWays; ++i) n.edge[i] = v[2 + i] / 10000.0f;
  if (std::fabs(n.cx) < 0.3f && std::fabs(n.cy) < 0.3f && host::gate_closed(n)) g = n;
}
constexpr const char* kFormat = "bind.format";   // 2: written since 2026-12-24, when the PlayStation pads' and the keyboard's defaults changed
}  // namespace

// ---------------------------------------------------------------- settings lines
void apply_controls(const Settings& s) {
  host::input_edit([&] {
    bool old_file = true, keyboard_changed = false, ps_changed[4]{};
    for (const auto& kv : s.controls) {
      if (kv.first == kFormat) old_file = false;
      if (kv.first.compare(0, 14, "bind.keyboard.") == 0) keyboard_changed = true;
      if (kv.first.compare(0, 7, "bind.ps") == 0 && kv.first.size() > 8 && kv.first[7] >= '1' && kv.first[7] <= '4') ps_changed[kv.first[7] - '1'] = true;
    }
    for (const Device& d : kDevices) for (int i = 0; i < d.count; ++i) reset({d.kind, i});
    // An older file lists what differs from the defaults of its time.
    if (old_file && keyboard_changed) host::g_key_bindings = host::old_key_bindings();
    for (int i = 0; i < 4; ++i) if (old_file && ps_changed[i]) host::g_ds4_bindings[i] = host::old_ds4_bindings();

    for (const auto& kv : s.controls) {
      const std::string& key = kv.first;
      const std::string& value = kv.second;
      // bind.<device><n>.<action>=<value>[:<level>]
      if (key.compare(0, 5, "bind.") != 0) continue;   // port1 to port4 of older files: ports are first come, first served now
      const size_t dot = key.find('.', 5);
      if (dot == std::string::npos) continue;
      const std::string device = key.substr(5, dot - 5), action = key.substr(dot + 1);
      for (const Device& d : kDevices) {
        const size_t tl = std::strlen(d.tag);
        if (device.compare(0, tl, d.tag) != 0) continue;
        PortSource at{d.kind, 0};
        if (d.count > 1) {
          if (device.size() != tl + 1 || device[tl] < '1' || device[tl] > '4') continue;
          at.index = device[tl] - '1';
        } else if (device.size() != tl) continue;
        if (has_feel(d.kind)) {
          host::PadShape& shape = host::g_pad_shapes[(int)d.kind][at.index];
          if (action == "Feel") feel_read(shape, value);
          else if (action == "Gate0") gate_read(shape.stick[0].gate, value);
          else if (action == "Gate1") gate_read(shape.stick[1].gate, value);
        }
        for (int a = 0; a < kActions; ++a) {
          if (action != kActionNames[a]) continue;
          char* end = nullptr;
          const unsigned long v = std::strtoul(value.c_str(), &end, 0);
          put(at, a, (uint32_t)v, (end && *end == ':') ? (int)std::strtoul(end + 1, nullptr, 0) : 0);
        }
      }
    }

    if (old_file && keyboard_changed) {   // the walk modifier is a box's Mod X now
      int* vk = host::g_key_bindings.vk;
      if (!vk[(int)BindAction::ModX]) vk[(int)BindAction::ModX] = vk[(int)BindAction::StickMod];
      vk[(int)BindAction::StickMod] = 0;
    }
    for (int i = 0; i < 4; ++i) {
      if (!old_file || !ps_changed[i]) continue;
      // Then L2 and R2 pressed a button from their first touch, and a light press on one clicked at the end of its travel.
      host::PadBindings& b = host::g_ds4_bindings[i];
      constexpr uint32_t kTriggers = host::DS4_L2 | host::DS4_R2;
      for (int a = 0; a < kActions; ++a)
        if ((b.mask[a] & kTriggers) && !b.level[a] && !host::is_analog_action(a)) b.level[a] = host::kPlayStationTriggerPress;
      for (int side = 0; side < 2; ++side) {
        const uint32_t light = b.mask[(int)BindAction::LAnalog + side] & kTriggers;
        uint32_t& full = b.mask[(int)BindAction::L + side];
        if (light && !(full & kTriggers)) full |= light;
      }
    }
  });
}

std::vector<std::pair<std::string, std::string>> store_controls() {
  std::vector<std::pair<std::string, std::string>> out;
  out.emplace_back(kFormat, "2");
  for (const Device& d : kDevices)
    for (int index = 0; index < d.count; ++index) {
      const PortSource at{d.kind, index};
      const std::string device = "bind." + (d.count > 1 ? std::string(d.tag) + std::to_string(index + 1) : std::string(d.tag)) + ".";
      for (int a = 0; a < kActions; ++a) {
        const uint32_t value = binding_get(at, a);
        const int level = level_get(at, a);
        if (value == default_binding(at, a) && !level) continue;
        char text[32];
        if (level) std::snprintf(text, sizeof text, "0x%X:%d", value, level);
        else std::snprintf(text, sizeof text, "0x%X", value);
        out.emplace_back(device + kActionNames[a], text);
      }
      if (!has_feel(d.kind)) continue;
      const host::PadShape& shape = host::g_pad_shapes[(int)d.kind][index];
      if (feel_text(shape) != feel_text({})) out.emplace_back(device + "Feel", feel_text(shape));
      for (int i = 0; i < 2; ++i)
        if (shape.stick[i].gate.on) out.emplace_back(device + "Gate" + std::to_string(i), gate_text(shape.stick[i].gate));
    }
  return out;
}

// ---------------------------------------------------------------- the Controls page
std::vector<host::PortSource> port_choices() {
  std::vector<host::PortSource> out = {{DeviceKind::None, 0}, {DeviceKind::Keyboard, 0}};
  for (DeviceKind k : {DeviceKind::GCAdapter, DeviceKind::XInputPad, DeviceKind::DS4Pad, DeviceKind::SwitchPro, DeviceKind::HidPad})
    for (int i = 0; i < 4; ++i) out.push_back({k, i});
  return out;
}

std::string source_name(const host::PortSource& s) {
  const std::string n = std::to_string(s.index + 1);
  switch (s.kind) {
    case DeviceKind::Keyboard: return "Keyboard";
    case DeviceKind::GCAdapter: return "GC adapter " + n;
    case DeviceKind::XInputPad: return "Xbox pad " + n;
    case DeviceKind::DS4Pad: return "PlayStation " + n;
    case DeviceKind::SwitchPro: return "Switch pad " + n;
    case DeviceKind::HidPad: return "Box / HID " + n;
    default: return "None";
  }
}

bool source_connected(const host::PortSource& s) {
  if (s.kind == DeviceKind::None) return false;
  host::DeviceTable now;
  std::array<PortSource, 4> ports;
  host::input_devices(now, ports);
  return now[(int)s.kind][s.index & 3].here;
}

void set_port_source(int port, const host::PortSource& s) {
  if (port < 0 || port > 3) return;
  if (s.kind != DeviceKind::None) host::input_seat(s, port);
  else if (const PortSource was = host::g_port_sources[port]; was.kind != DeviceKind::None) host::input_seat(was, 4);
}

bool has_feel(DeviceKind k) { return k == DeviceKind::XInputPad || k == DeviceKind::DS4Pad || k == DeviceKind::SwitchPro; }

std::vector<int> bindable_actions(DeviceKind k) {
  std::vector<int> out;
  if (k == DeviceKind::Keyboard || k == DeviceKind::HidPad) {
    for (int a = 0; a < kActions; ++a) {   // a keyboard is a box: its walk modifiers and shields are Mod X to Mid shield
      const BindAction b = (BindAction)a;
      if (k == DeviceKind::Keyboard && (b == BindAction::StickMod || b == BindAction::LAnalog || b == BindAction::RAnalog)) continue;
      out.push_back(a);
    }
    return out;
  }
  for (int a = 0; a <= (int)BindAction::DRight; ++a) {
    out.push_back(a);
    if (a == (int)BindAction::R) { out.push_back((int)BindAction::LAnalog); out.push_back((int)BindAction::RAnalog); }
  }
  if (has_feel(k)) {
    for (int a = (int)BindAction::CUp; a <= (int)BindAction::SRight; ++a) out.push_back(a);
    out.push_back((int)BindAction::StickMod);
  }
  return out;
}

const char* action_name(int a) { return a >= 0 && a < kActions ? kActionLabels[a] : "?"; }

uint32_t binding_get(const PortSource& d, int a) {
  uint32_t v = 0;
  if (a >= 0 && a < kActions) with_table(d, [&](auto& in, uint8_t*) { v = (uint32_t)in[a]; });
  return v;
}
int level_get(const PortSource& d, int a) {
  int v = 0;
  if (a >= 0 && a < kActions) with_table(d, [&](auto&, uint8_t* lv) { v = lv[a]; });
  return v;
}
void level_set(const PortSource& d, int a, int level) {
  if (a < 0 || a >= kActions) return;
  host::input_edit([&] { with_table(d, [&](auto&, uint8_t* lv) { lv[a] = (uint8_t)std::clamp(level, 0, 255); }); });
}
host::Placed binding_place(const PortSource& d, int a, uint32_t input) {
  host::Placed r;
  if (a < 0 || a >= kActions || !input) return r;
  host::input_edit([&] {
    with_table(d, [&](auto& in, uint8_t*) {
      r = host::pad_place(in, a, input, host::analog_inputs(d.kind));
    });
  });
  return r;
}
void bindings_reset(const PortSource& d) { host::input_edit([&] { reset(d); }); }

namespace {
std::string join_bits(uint32_t v, const char* const* names, int bits) {
  std::string out;
  static const char* const sticks[8] = {"Left stick up", "Left stick down", "Left stick left", "Left stick right",
                                        "Right stick up", "Right stick down", "Right stick left", "Right stick right"};
  for (int b = 0; b < 8; ++b)
    if (v & (host::PAD_IN_LS_UP << b)) { if (!out.empty()) out += " + "; out += sticks[b]; }
  for (int b = 0; b < bits; ++b)
    if (v & (1u << b)) { if (!out.empty()) out += " + "; out += names[b] ? names[b] : "?"; }
  return out;
}
std::string key_name(int vk) {
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, (char)vk);
  if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
  switch (vk) {
    case VK_UP: return "Up"; case VK_DOWN: return "Down"; case VK_LEFT: return "Left"; case VK_RIGHT: return "Right";
    case VK_RETURN: return "Enter"; case VK_SPACE: return "Space"; case VK_TAB: return "Tab"; case VK_BACK: return "Backspace";
    case VK_SHIFT: return "Shift"; case VK_LSHIFT: return "Left Shift"; case VK_RSHIFT: return "Right Shift";
    case VK_CONTROL: return "Ctrl"; case VK_LCONTROL: return "Left Ctrl"; case VK_RCONTROL: return "Right Ctrl";
    case VK_MENU: return "Alt"; case VK_LMENU: return "Left Alt"; case VK_RMENU: return "Right Alt";
    case VK_CAPITAL: return "Caps Lock"; case VK_INSERT: return "Insert"; case VK_DELETE: return "Delete";
    case VK_HOME: return "Home"; case VK_END: return "End"; case VK_PRIOR: return "Page Up"; case VK_NEXT: return "Page Down";
    case VK_OEM_COMMA: return ","; case VK_OEM_PERIOD: return "."; case VK_OEM_1: return ";"; case VK_OEM_2: return "/";
    case VK_OEM_3: return "`"; case VK_OEM_4: return "["; case VK_OEM_5: return "\\"; case VK_OEM_6: return "]";
    case VK_OEM_7: return "'"; case VK_OEM_MINUS: return "-"; case VK_OEM_PLUS: return "=";
    default: { char t[16]; std::snprintf(t, sizeof t, "Key %02X", vk & 0xFF); return t; }
  }
}
}  // namespace

std::string input_name(DeviceKind d, uint32_t v) {
  if (!v) return "None";
  static const char* const gc[16] = {"D-pad left", "D-pad right", "D-pad down", "D-pad up", "Z", "R", "L", nullptr,
                                     "A", "B", "X", "Y", "Start", nullptr, nullptr, nullptr};
  static const char* const xbox[16] = {"D-pad up", "D-pad down", "D-pad left", "D-pad right", "Start", "Back", "LS", "RS",
                                       "LB", "RB", "LT", "RT", "A", "B", "X", "Y"};
  static const char* const ps[16] = {"D-pad up", "D-pad down", "D-pad left", "D-pad right", "Square", "Cross", "Circle",
                                     "Triangle", "L1", "R1", "L2", "R2", "Share", "Options", "L3", "R3"};
  static const char* const sw[16] = {"D-pad up", "D-pad down", "D-pad left", "D-pad right", "B", "A", "Y", "X",
                                     "L", "R", "ZL", "ZR", "Minus", "Plus", "L3", "R3"};
  switch (d) {
    case DeviceKind::Keyboard: return key_name((int)v);
    case DeviceKind::GCAdapter: return join_bits(v, gc, 16);
    case DeviceKind::XInputPad: return join_bits(v, xbox, 16);
    case DeviceKind::DS4Pad: return join_bits(v, ps, 16);
    case DeviceKind::SwitchPro: return join_bits(v, sw, 16);
    case DeviceKind::HidPad: {
      std::string out;
      for (int b = 0; b < 32; ++b) {
        if (!(v & (1u << b))) continue;
        if (!out.empty()) out += " + ";
        if (b >= 28) { static const char* hat[4] = {"Hat up", "Hat right", "Hat down", "Hat left"}; out += hat[b - 28]; }
        else out += "Button " + std::to_string(b + 1);
      }
      return out;
    }
    default: return "?";
  }
}

std::string input_label(DeviceKind d, uint32_t v) {
  if (!v) return "";
  if (d == DeviceKind::Keyboard) {
    const int vk = (int)v;
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "NUM " + std::to_string(vk - VK_NUMPAD0);
    switch (vk) {
      case VK_LSHIFT: return "L SHIFT"; case VK_RSHIFT: return "R SHIFT"; case VK_LCONTROL: return "L CTRL";
      case VK_RCONTROL: return "R CTRL"; case VK_LMENU: return "L ALT"; case VK_RMENU: return "R ALT";
      case VK_BACK: return "BACK"; case VK_CAPITAL: return "CAPS"; case VK_INSERT: return "INS"; case VK_DELETE: return "DEL";
      case VK_PRIOR: return "PG UP"; case VK_NEXT: return "PG DN";
      case VK_MULTIPLY: return "NUM X"; case VK_ADD: return "NUM +"; case VK_SUBTRACT: return "NUM -"; case VK_DECIMAL: return "NUM .";
      case VK_DIVIDE: return "NUM /"; case VK_LWIN: return "L WIN"; case VK_RWIN: return "R WIN"; case VK_APPS: return "MENU";
      default: break;
    }
    std::string s = key_name(vk);
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
  }
  int bit = 0;
  while (!(v >> bit & 1)) ++bit;
  static const char* const sticks[8] = {"LS UP", "LS DOWN", "LS LEFT", "LS RIGHT", "RS UP", "RS DOWN", "RS LEFT", "RS RIGHT"};
  static const char* const gc[16] = {"D-LEFT", "D-RIGHT", "D-DOWN", "D-UP", "Z", "R", "L", "", "A", "B", "X", "Y", "START", "", "", ""};
  static const char* const xbox[16] = {"D-UP", "D-DOWN", "D-LEFT", "D-RIGHT", "START", "BACK", "LS IN", "RS IN",
                                       "LB", "RB", "LT", "RT", "A", "B", "X", "Y"};
  static const char* const ps[16] = {"D-UP", "D-DOWN", "D-LEFT", "D-RIGHT", "SQUARE", "CROSS", "CIRCLE", "TRIANGLE",
                                     "L1", "R1", "L2", "R2", "SHARE", "OPTIONS", "L3", "R3"};
  static const char* const sw[16] = {"D-UP", "D-DOWN", "D-LEFT", "D-RIGHT", "B", "A", "Y", "X", "L", "R", "ZL", "ZR",
                                     "MINUS", "PLUS", "LS IN", "RS IN"};
  if (d == DeviceKind::HidPad) {
    static const char* const hat[4] = {"HAT UP", "HAT RIGHT", "HAT DOWN", "HAT LEFT"};
    return bit >= 28 ? hat[bit - 28] : "BUTTON " + std::to_string(bit + 1);
  }
  if (bit >= 16) return bit < 24 ? sticks[bit - 16] : "";
  return (d == DeviceKind::GCAdapter ? gc : d == DeviceKind::XInputPad ? xbox : d == DeviceKind::DS4Pad ? ps : sw)[bit];
}

}  // namespace app
