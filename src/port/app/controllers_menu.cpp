// SPDX-License-Identifier: GPL-2.0-or-later
#include "controllers_menu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

#include "controls.h"
#include "input_devices.h"
#include "test_env.h"

namespace mu {
#include "mu_host.h"
}

namespace app::controllers_menu {
namespace {
using host::BindAction;
using host::DeviceKind;
using host::PortSource;
static_assert(mu::MU_CTL_KEYBOARD == (int)DeviceKind::Keyboard && mu::MU_CTL_XBOX == (int)DeviceKind::XInputPad && mu::MU_CTL_PS == (int)DeviceKind::DS4Pad &&
              mu::MU_CTL_GC == (int)DeviceKind::GCAdapter && mu::MU_CTL_SWITCH == (int)DeviceKind::SwitchPro && mu::MU_CTL_BOX == (int)DeviceKind::HidPad &&
              mu::MU_CTL_KINDS == host::kDeviceKinds);
static_assert(mu::MU_CTL_ACTIONS == (int)BindAction::Count && mu::MU_CTL_R == (int)BindAction::R && mu::MU_CTL_DR == (int)BindAction::DRight &&
              mu::MU_CTL_CU == (int)BindAction::CUp && mu::MU_CTL_SU == (int)BindAction::SUp && mu::MU_CTL_SR == (int)BindAction::SRight &&
              mu::MU_CTL_LA == (int)BindAction::LAnalog && mu::MU_CTL_MODX == (int)BindAction::ModX && mu::MU_CTL_STICKMOD == (int)BindAction::StickMod);
static_assert(sizeof mu::MuControllersStatus::ring == sizeof(float) * (2 + host::kGateWays));

Link g_link;
double g_changed = 0;   // when: saved a second after the last change
PortSource g_focus;
int g_capture = 0, g_other = -1, g_capture_action = 0;
struct { int stick = -1; host::StickGate gate; float x = 0, y = 0; } g_round;   // the stick being measured
uint32_t g_was[4]{};
int g_newest[4] = {-1, -1, -1, -1};

int number(PortSource d) { return d.kind == DeviceKind::None ? 0 : (int)d.kind * 4 + (d.kind == DeviceKind::Keyboard ? 0 : d.index & 3); }
PortSource device(int n) { return n >= 4 && n < host::kDeviceKinds * 4 ? PortSource{(DeviceKind)(n / 4), n / 4 == 1 ? 0 : n % 4} : PortSource{}; }
void copy(char* to, size_t room, const std::string& s) { const size_t n = std::min(room - 1, s.size()); std::memcpy(to, s.data(), n); to[n] = 0; }
void changed() { g_changed = host::now_seconds(); }
void save() {
  g_changed = 0;
  g_link.settings->controls = store_controls();
  if (g_link.save) g_link.save();
}

// As the game reads a pad: a push past 80 is cut to 80, a trigger past 140 to 140 (HSD_PadClamp's numbers in Melee).
void pad_of(mu::MuControllerPad& to, const host::PadState& p, uint32_t actions) {
  auto stick = [](int x, int y, signed char& a, signed char& b) {
    const float n = std::sqrt((float)(x * x + y * y)), k = n > 80 ? 80 / n : 1.0f;
    a = (signed char)(x * k); b = (signed char)(y * k);
  };
  to.actions = actions;
  to.button = p.button;
  stick(p.stick_x, p.stick_y, to.sx, to.sy);
  stick(p.sub_x, p.sub_y, to.cx, to.cy);
  to.l = std::min<uint8_t>(p.trig_l, 140); to.r = std::min<uint8_t>(p.trig_r, 140);
}
uint32_t actions_of(uint16_t button) {   // a script's pad has no controller behind it
  uint32_t a = 0;
  for (int i = 0; i <= mu::MU_CTL_DR; ++i) if (button & host::kActionPadBit[i]) a |= 1u << i;
  return a;
}

// A controller's sticks after its mapping, before they are calibrated: what a calibration measures.
void raw_sticks(PortSource d, const host::PadRaw& in, signed char out[4]) {
  if (!has_feel(d.kind)) { out[0] = in.lx; out[1] = in.ly; out[2] = in.rx; out[3] = in.ry; return; }
  const uint32_t a = host::analog_inputs(d.kind), l = a & (0u - a), r = a & ~l;
  auto way = [&](BindAction b) { return host::push_of(binding_get(d, (int)b), in, l, r); };
  out[0] = host::axis_clamp(way(BindAction::SRight) - way(BindAction::SLeft));
  out[1] = host::axis_clamp(way(BindAction::SUp) - way(BindAction::SDown));
  out[2] = host::axis_clamp(way(BindAction::CRight) - way(BindAction::CLeft));
  out[3] = host::axis_clamp(way(BindAction::CUp) - way(BindAction::CDown));
}
uint8_t depth_of(PortSource d, int action, const host::DeviceNow& now) {
  if (d.kind == DeviceKind::Keyboard) return now.actions >> action & 1 ? 255 : 0;
  const uint32_t m = binding_get(d, action), a = host::analog_inputs(d.kind), l = a & (0u - a), r = a & ~l;
  int v = has_feel(d.kind) ? host::way_travel(host::stick_way(m, now.raw)) : 0;
  if (m & l) v = std::max<int>(v, now.raw.left);
  if (m & r) v = std::max<int>(v, now.raw.right);
  if (now.raw.buttons & m & ~(a | host::kPadStickBits)) v = 255;
  if (d.kind == DeviceKind::HidPad && (now.raw.buttons & m)) v = 255;   // 32 plain buttons: the stick bits are buttons there
  return (uint8_t)std::min(v, 255);
}

void ring_of(float out[2 + host::kGateWays], const host::StickGate& g) {
  out[0] = g.cx; out[1] = g.cy;
  std::copy(std::begin(g.edge), std::end(g.edge), out + 2);
}
host::PadShape& shape_of(PortSource d) { return host::g_pad_shapes[(int)d.kind][d.index & 3]; }

void frame(mu::MuControllersStatus& s) {
  static host::DeviceTable now;
  std::array<PortSource, 4> ports;
  std::memset(&s, 0, sizeof s);
  host::input_devices(now, ports);
  if (host::input_script_active()) {   // a script's ports, as GameCube controllers unless a test says otherwise
    host::PadState pads[4];
    host::input_last_pads(pads);
    for (int p = 0; p < 4; ++p) {
      if (pads[p].err != 0) continue;
      if (ports[p].kind == DeviceKind::None) { host::input_seat({DeviceKind::GCAdapter, p}, p); ports[p] = {DeviceKind::GCAdapter, p}; }
      host::DeviceNow& d = now[(int)ports[p].kind][ports[p].index & 3];
      d = {};
      d.here = true; d.pad = pads[p]; d.actions = actions_of(pads[p].button);
      d.raw.left = pads[p].trig_l; d.raw.right = pads[p].trig_r;
      d.raw.lx = pads[p].stick_x; d.raw.ly = pads[p].stick_y; d.raw.rx = pads[p].sub_x; d.raw.ry = pads[p].sub_y;
      static uint32_t held[4]; static int last = 0, count = 0;
      if (d.actions & ~held[p]) { last = number(ports[p]); ++count; }
      held[p] = d.actions;
      s.last = last; s.presses = count;
    }
  } else {
    PortSource last;
    s.presses = (int)host::input_presses(last);
    s.last = number(last);
    s.asks = number(host::input_take_asking());
  }
  auto pad = [&](mu::MuControllerPad& to, PortSource d) -> const host::DeviceNow& {
    const host::DeviceNow& n = now[(int)d.kind][d.index & 3];
    to.port = host::PortSeats::port_of(ports, d);
    if (n.here) pad_of(to, n.pad, n.actions);
    return n;
  };
  for (int k = 1; k < host::kDeviceKinds; ++k)
    for (int i = 0; i < 4; ++i)
      if (now[k][i].here) s.here |= 1u << (k * 4 + i);
  for (int p = 0; p < 4; ++p) {
    const PortSource d = ports[p];
    s.port[p] = number(d);
    s.does[p] = -1;
    s.pad[p].port = p;
    if (d.kind == DeviceKind::None) { g_was[p] = 0; g_newest[p] = -1; continue; }
    pad(s.pad[p], d);
    const uint32_t held = s.pad[p].actions, newly = held & ~g_was[p];
    for (int a = 0; a < mu::MU_CTL_ACTIONS; ++a) if (newly >> a & 1) { g_newest[p] = a; break; }   // L and R before their light press
    if (g_newest[p] >= 0 && !(held >> g_newest[p] & 1)) {
      g_newest[p] = -1;
      for (int a = 0; a < mu::MU_CTL_ACTIONS && g_newest[p] < 0; ++a) if (held >> a & 1) g_newest[p] = a;
    }
    g_was[p] = held;
    if (g_newest[p] < 0) continue;
    s.does[p] = (signed char)g_newest[p];
    copy(s.pressed[p], sizeof s.pressed[p], input_label(d.kind, binding_get(d, g_newest[p])));
  }
  s.focus.port = -1;
  if (g_focus.kind != DeviceKind::None) {
    const host::DeviceNow& n = pad(s.focus, g_focus);
    if (n.here) {
      s.sent_ok = g_focus.kind == DeviceKind::GCAdapter && host::gcadapter_sent(g_focus.index, s.sent);
      raw_sticks(g_focus, n.raw, s.raw);
      for (int a = 0; a < mu::MU_CTL_ACTIONS; ++a) s.depth[a] = depth_of(g_focus, a, n);
    }
    if (g_round.stick >= 0) {
      const float x = s.raw[g_round.stick * 2] / 127.0f - g_round.gate.cx, y = s.raw[g_round.stick * 2 + 1] / 127.0f - g_round.gate.cy;
      if (n.here) host::gate_measure(g_round.gate, g_round.x, g_round.y, x, y);
      g_round.x = x; g_round.y = y;
      ring_of(s.ring, g_round.gate);
      s.closed = host::gate_closed(g_round.gate);
    }
  }
  if (g_capture == mu::MU_CTL_LISTENING) {
    uint32_t input = 0;
    const int got = host::input_poll_capture(input);
    if (got < 0) g_capture = mu::MU_CTL_CANCELLED;
    else if (got > 0) {
      const host::Placed r = binding_place(g_focus, g_capture_action, input);
      g_capture = r.done ? mu::MU_CTL_PLACED : mu::MU_CTL_REFUSED;
      g_other = r.other;
      if (r.done) changed();
    }
  }
  s.capture = g_capture;
  s.other = g_other;
  const Settings& o = *g_link.settings;
  s.option[mu::MU_CTL_BACKGROUND] = o.background_input;
  s.option[mu::MU_CTL_MENU] = o.menu_buttons_on && o.menu_buttons;
  s.option[mu::MU_CTL_CLIP] = o.clip_buttons_on && o.clip_buttons;
  s.option[mu::MU_CTL_MENU_BUTTONS] = o.menu_buttons;
  s.option[mu::MU_CTL_CLIP_BUTTONS] = o.clip_buttons;
  if (g_changed > 0 && host::now_seconds() - g_changed > 1.0) save();
}

// ---- a controller's numbers, in percent
struct Number { int* at; int lo, hi; };
Number number_of(host::PadShape& s, int id) {
  switch (id) {
    case mu::MU_CTL_SDEAD: return {&s.stick[0].dead, 0, 50};
    case mu::MU_CTL_SRANGE: return {&s.stick[0].range, 50, 100};
    case mu::MU_CTL_CDEAD: return {&s.stick[1].dead, 0, 50};
    case mu::MU_CTL_CRANGE: return {&s.stick[1].range, 50, 100};
    case mu::MU_CTL_PUSH: return {&s.push, 5, 95};
    case mu::MU_CTL_LSTART: return {&s.trig[0].start, 0, 60};
    case mu::MU_CTL_LTOP: return {&s.trig[0].top, 20, 100};
    case mu::MU_CTL_RSTART: return {&s.trig[1].start, 0, 60};
    case mu::MU_CTL_RTOP: return {&s.trig[1].top, 20, 100};
    default: return {nullptr, 0, 0};
  }
}
constexpr int kClickPercent = 78, kDepthPercent = 39;   // no level set: kDefaultTriggerClick, kDefaultAnalogDepth
int press_percent(PortSource d, int action) { const int l = level_get(d, action); return l ? host::level_percent(l) : kClickPercent; }
int deep_percent(PortSource d, int action) { const int l = level_get(d, action); return l ? host::level_percent(l) : kDepthPercent; }
int set_number(PortSource d, int id, int v) {
  if (id == mu::MU_CTL_LDEP || id == mu::MU_CTL_RDEP) {
    v = std::clamp(v, 20, 99);
    level_set(d, id == mu::MU_CTL_LDEP ? mu::MU_CTL_LA : mu::MU_CTL_RA, v == kDepthPercent ? 0 : host::percent_level(v));
  } else if (id == mu::MU_CTL_LCLICK || id == mu::MU_CTL_RCLICK || (id >= mu::MU_CTL_DEPTH && id < mu::MU_CTL_DEPTH + mu::MU_CTL_ACTIONS)) {
    v = std::clamp(v, id < mu::MU_CTL_DEPTH ? 10 : 5, 100);
    level_set(d, id == mu::MU_CTL_LCLICK ? mu::MU_CTL_L : id == mu::MU_CTL_RCLICK ? mu::MU_CTL_R : id - mu::MU_CTL_DEPTH, v == kClickPercent ? 0 : host::press_level(v));
  } else {
    const Number n = number_of(shape_of(d), id);
    if (!n.at) return 0;
    host::input_edit([&] { *n.at = std::clamp(v, n.lo, n.hi); });
  }
  return 1;
}

int describe(PortSource d, mu::MuControllerDevice& o) {
  std::memset(&o, 0, sizeof o);
  if (d.kind == DeviceKind::None) return 0;
  const uint32_t part = host::analog_inputs(d.kind) | host::kPadStickBits;
  o.own = has_feel(d.kind);
  for (int a : bindable_actions(d.kind)) o.can |= 1u << a;
  for (int a = 0; a < mu::MU_CTL_ACTIONS; ++a) {
    const uint32_t m = binding_get(d, a);
    copy(o.name[a], sizeof o.name[a], input_label(d.kind, m));
    o.travels[a] = o.own && (m & part);
    o.depth[a] = (uint8_t)press_percent(d, a);
  }
  for (int v = 0; v < mu::MU_CTL_LCLICK; ++v) o.value[v] = *number_of(shape_of(d), v).at;
  o.value[mu::MU_CTL_LCLICK] = press_percent(d, mu::MU_CTL_L); o.value[mu::MU_CTL_RCLICK] = press_percent(d, mu::MU_CTL_R);
  o.value[mu::MU_CTL_LDEP] = deep_percent(d, mu::MU_CTL_LA); o.value[mu::MU_CTL_RDEP] = deep_percent(d, mu::MU_CTL_RA);
  for (int i = 0; i < 2; ++i) { o.measured[i] = shape_of(d).stick[i].gate.on; ring_of(o.ring[i], shape_of(d).stick[i].gate); }
  return 1;
}

int round(int stick, int what) {
  if (!has_feel(g_focus.kind) || stick < 0 || stick > 1) return 0;
  if (what == mu::MU_CTL_DROP) { g_round.stick = -1; return 1; }
  if (what == mu::MU_CTL_MIDDLE) {
    host::DeviceTable now;
    std::array<PortSource, 4> ports;
    host::input_devices(now, ports);
    const host::DeviceNow& n = now[(int)g_focus.kind][g_focus.index & 3];
    if (!n.here) return 0;
    signed char raw[4];
    raw_sticks(g_focus, n.raw, raw);
    host::StickGate g;
    g.cx = raw[stick * 2] / 127.0f; g.cy = raw[stick * 2 + 1] / 127.0f;
    if (std::fabs(g.cx) >= 0.3f || std::fabs(g.cy) >= 0.3f) return 0;
    g_round = {stick, g, 0, 0};
    return 1;
  }
  if (g_round.stick != stick || !host::gate_closed(g_round.gate)) return 0;
  g_round.gate.on = true;
  host::input_edit([&] { shape_of(g_focus).stick[stick].gate = g_round.gate; });
  g_round.stick = -1;
  changed();
  return 1;
}

void leave() {
  if (g_capture == mu::MU_CTL_LISTENING) host::input_cancel_capture();
  g_capture = 0;
  g_round.stick = -1;
  g_focus = {};
  host::input_hold_seats(false);
  host::input_hold_shortcuts(false);
  if (g_changed > 0) save();
}

int option(int k, int v) {
  Settings& s = *g_link.settings;
  const uint16_t mask = (uint16_t)(v & 0x1F7F);
  switch (k) {
    case mu::MU_CTL_BACKGROUND: s.background_input = v != 0; break;
    case mu::MU_CTL_MENU: s.menu_buttons_on = v != 0; if (v && !s.menu_buttons) s.menu_buttons = kDefaultMenuButtons; break;
    case mu::MU_CTL_CLIP: s.clip_buttons_on = v != 0; if (v && !s.clip_buttons) s.clip_buttons = kDefaultClipButtons; break;
    case mu::MU_CTL_MENU_BUTTONS: if (!mask) return 0; s.menu_buttons = mask; break;
    case mu::MU_CTL_CLIP_BUTTONS: if (!mask) return 0; s.clip_buttons = mask; break;
    default: return 0;
  }
  if (g_link.apply) g_link.apply();
  changed();
  return 1;
}

void test_seats() {   // MELEE_TEST_CONTROLLERS=xbox,gc,keyboard (hidden, scripted runs): what stands on ports 1 to 4
  const char* t = host::input_script_active() ? host::test_env::getenv("MELEE_TEST_CONTROLLERS") : nullptr;
  static bool done = false;
  if (!t || done) return;
  done = true;
  static const char* const names[mu::MU_CTL_KINDS] = {"none", "keyboard", "xbox", "ps", "gc", "switch", "box"};
  std::string s = t;
  int used[mu::MU_CTL_KINDS]{};
  for (int p = 0; p < 4 && !s.empty(); ++p) {
    const size_t c = s.find(',');
    for (int k = 1; k < mu::MU_CTL_KINDS; ++k) if (s.substr(0, c) == names[k]) host::input_seat({(DeviceKind)k, used[k]++}, p);
    s = c == std::string::npos ? "" : s.substr(c + 1);
  }
}
}  // namespace

void link(Link l) { g_link = std::move(l); }

int32_t call(int32_t op, int32_t a, int32_t b, void* io) {
  if (!g_link.settings) return 0;
  switch (op) {
    case mu::MU_CTL_OP_OPEN:
      host::input_take_asking();   // one from before the menu opened
      leave();
      test_seats();
      std::fill(std::begin(g_newest), std::end(g_newest), -1);
      return 1;
    case mu::MU_CTL_OP_FRAME: frame(*(mu::MuControllersStatus*)io); return 1;
    case mu::MU_CTL_OP_DEVICE: return describe(device(a), *(mu::MuControllerDevice*)io);
    case mu::MU_CTL_OP_SET: {
      const PortSource d = device(a);
      if (!has_feel(d.kind) || !set_number(d, b, *(const int32_t*)io)) return 0;
      changed();
      return 1;
    }
    case mu::MU_CTL_OP_SEAT:
      if (const PortSource d = device(a); d.kind != DeviceKind::None) { host::input_seat(d, b); return 1; }
      return 0;
    case mu::MU_CTL_OP_CARRY: host::input_hold_seats(a != 0); return 1;
    case mu::MU_CTL_OP_CAPTURE: {
      if (g_capture == mu::MU_CTL_LISTENING) host::input_cancel_capture();
      g_capture = 0;
      g_other = -1;
      const PortSource d = device(a);
      if (d.kind == DeviceKind::None || b < 0 || b >= mu::MU_CTL_ACTIONS) return 1;
      g_focus = d;
      g_capture_action = b;
      g_capture = mu::MU_CTL_LISTENING;
      host::input_begin_capture(d);
      return 1;
    }
    case mu::MU_CTL_OP_FOCUS:
      if (const PortSource d = device(a); d != g_focus) { g_focus = d; g_round.stick = -1; }
      return 1;
    case mu::MU_CTL_OP_RESET:
      if (const PortSource d = device(a); d.kind != DeviceKind::None) { bindings_reset(d); changed(); return 1; }
      return 0;
    case mu::MU_CTL_OP_ROUND: return round(a, b);
    case mu::MU_CTL_OP_OPTION: return option(a, b);
    case mu::MU_CTL_OP_QUIET: host::input_hold_shortcuts(a != 0); return 1;
    case mu::MU_CTL_OP_CLOSE: leave(); return 1;
    default: return 0;
  }
}

}  // namespace app::controllers_menu
