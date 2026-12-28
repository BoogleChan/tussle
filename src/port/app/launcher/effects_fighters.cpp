// The replay preview's effects that come from the fighters (effects.h): each fighter's action
// script as the action plays (ftaction.c's events 10, 19 and 49; ftCo_8009F834), what the specials'
// code spawns (ftfoxspeciallw.c, ftfoxspecialhi.c, ftfoxspecials.c, ftmarsspecialn.c,
// ftmarsspeciallw.c), Fighter_ChangeMotionState taking a fighter's effects away, the sword trail
// (ftafterimage.c), and the items the replay records for Fox's and Falco's specials (itfoxblaster.c,
// itfoxlaser.c, itfoxillusion.c).
// SPDX-License-Identifier: GPL-2.0-or-later
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstring>

#include "effects.h"
#include "effects_specials.h"
#include "fighter_script.h"

namespace launcher {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kHalfPi = 1.57079632679490f;
constexpr uint32_t JOBJ_HIDDEN = 1u << 4;

float f32_of(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }

// Internal kinds the specials below belong to.
constexpr int kFox = 1, kFalco = 22, kMarth = 18, kRoy = 26, kLink = 6, kYoungLink = 20, kPeach = 9;
bool fox_like(int kind) { return kind == kFox || kind == kFalco; }
bool marth_like(int kind) { return kind == kMarth || kind == kRoy; }

// Fighter_Part numbers used here.
constexpr int kTopN = 0, kTransN = 1, kXRotN = 2, kHipN = 4, kRShoulderN = 35, kRThumbNb = 49;

// Fox's and Falco's action states (ftFx_MS_*, from ftCo_MS_Count = 341).
enum : int {
  kFxNStart = 341, kFxNLoop, kFxNEnd, kFxAirNStart, kFxAirNLoop, kFxAirNEnd,
  kFxSStart, kFxS, kFxSEnd, kFxAirSStart, kFxAirS, kFxAirSEnd,
  kFxHiHold, kFxHiHoldAir, kFxHi, kFxAirHi, kFxHiLanding, kFxHiFall, kFxHiBound,
  kFxLwStart, kFxLwLoop, kFxLwHit, kFxLwEnd, kFxLwTurn, kFxAirLwStart, kFxAirLwLoop, kFxAirLwHit, kFxAirLwEnd, kFxAirLwTurn,
};
// Marth's and Roy's (ftMs_MS_*).
enum : int {
  kMsNStart = 341, kMsNLoop, kMsNEnd0, kMsNEnd1, kMsAirNStart, kMsAirNLoop, kMsAirNEnd0, kMsAirNEnd1,
  kMsLw = 369, kMsLwHit, kMsAirLw, kMsAirLwHit,
};

// The states between which a change keeps a fighter's effects (Ft_MF_KeepGfx: a special's ground
// and air halves, its loops), by group; 0: a change of state takes them away.
int gfx_group(int kind, int action) {
  if (fox_like(kind)) {
    switch (action) {
      case kFxNStart: case kFxNLoop: case kFxNEnd: case kFxAirNStart: case kFxAirNLoop: case kFxAirNEnd: return 1;
      case kFxSStart: case kFxAirSStart: return 2;
      case kFxS: case kFxAirS: return 3;
      case kFxSEnd: case kFxAirSEnd: return 4;
      case kFxHiHold: case kFxHiHoldAir: return 5;
      case kFxHi: case kFxAirHi: return 6;
      case kFxLwStart: case kFxAirLwStart: return 7;
      case kFxLwLoop: case kFxAirLwLoop: case kFxLwTurn: case kFxAirLwTurn: return 8;
      case kFxLwHit: case kFxAirLwHit: return 9;
      case kFxLwEnd: case kFxAirLwEnd: return 10;
      default: return 0;
    }
  }
  if (marth_like(kind)) {
    switch (action) {
      case kMsNStart: case kMsNLoop: case kMsAirNStart: case kMsAirNLoop: return 1;
      case kMsNEnd0: case kMsNEnd1: case kMsAirNEnd0: case kMsAirNEnd1: return 2;
      case kMsLw: case kMsAirLw: return 3;
      case kMsLwHit: case kMsAirLwHit: return 4;
      default: return 0;
    }
  }
  for (size_t i = 0; i < sizeof kKeptStates / sizeof kKeptStates[0]; ++i) {
    const KeptStates& k = kKeptStates[i];
    if (k.kind != kind && k.kind2 != kind) continue;
    for (int s : k.state) if (s == action) return 100 + (int)i;
  }
  return 0;
}

// A word of the character's own attributes (ftData +4: Fighter::dat_attrs).
uint32_t special_attr(const FighterModel& fm, uint32_t offset) {
  const Archive& d = fm.data();
  uint32_t ft = 0, attrs = 0, w = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 4, &attrs) || !d.u32(attrs + offset, &w)) return 0;
  return w;
}

// The action's script (ftData's action table, +0x0C of its motion's entry).
uint32_t script_of(const FighterModel& fm, int state) {
  const int motion = fm.motion_of(state);
  if (motion < 0) return 0;
  const Archive& d = fm.data();
  uint32_t ft = 0, table = 0, script = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 0x0C, &table) || !d.pointer(table + 0x18u * (uint32_t)motion + 0x0C, &script)) return 0;
  return script;
}

// Raptor Boost and Gerudo Dragon finding someone (ftCaptain's SpecialS_OnDetect): entered with Ft_MF_UpdateCmd, which
// passes the new script's first events by without doing them (ftAction_8007349C).
bool first_events_passed(int kind, int was, int now) {
  return (kind == 2 || kind == 25) && (was == 349 || was == 351) && (now == 350 || now == 352);
}

// A float of the fighter's common attributes (ftData +0: ftCommonAttributes).
float common_attr(const FighterModel& fm, uint32_t offset, float fallback) {
  const Archive& d = fm.data();
  uint32_t ft = 0, attrs = 0, w = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft, &attrs) || !d.u32(attrs + offset, &w)) return fallback;
  return f32_of(w);
}

// SwordAttrs (the afterimage's look: Marth's and Roy's special attributes +0x78, Link's +0x64).
struct SwordAttrs {
  float inner_k = 0, outer_k = 0;
  uint8_t alpha_new = 0, alpha_old = 0, inner[3] = {}, outer[3] = {};
  int part = 0;   // the blade's joint (an index of the fighter's joints, not a Fighter_Part)
  float inner_reach = 0, outer_reach = 0;
};
bool sword_attrs(const FighterModel& fm, SwordAttrs& out) {
  uint32_t at_offset = 0;
  switch (fm.kind()) {
    case kMarth: case kRoy: at_offset = 0x78; break;
    case kLink: case kYoungLink: at_offset = 0x64; break;
    default: return false;
  }
  const Archive& d = fm.data();
  uint32_t ft = 0, special = 0, w = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 4, &special)) return false;
  const uint32_t at = special + at_offset;
  const uint8_t* b = d.bytes(at, 0x20);
  if (!b) return false;
  d.u32(at, &w); out.inner_k = f32_of(w);
  d.u32(at + 4, &w); out.outer_k = f32_of(w);
  out.alpha_new = b[8];
  out.alpha_old = b[9];
  for (int k = 0; k < 3; ++k) { out.inner[k] = b[0xA + k]; out.outer[k] = b[0xE + k]; }
  d.u32(at + 0x14, &w); out.part = (int)w;
  d.u32(at + 0x18, &w); out.inner_reach = f32_of(w);
  d.u32(at + 0x1C, &w); out.outer_reach = f32_of(w);
  return out.part >= 0 && out.part < 256;
}

// The Beam Sword's (it_80285300: its own attributes +0x1C, read as a fighter's); its reach is the
// blade's as the trail samples it.
bool item_sword_attrs(const Archive& d, uint32_t special, SwordAttrs& out) {
  if (!special) return false;
  const uint32_t at = special + 0x1C;
  const uint8_t* b = d.bytes(at, 0x14);
  if (!b) return false;
  uint32_t w = 0;
  d.u32(at, &w); out.inner_k = f32_of(w);
  d.u32(at + 4, &w); out.outer_k = f32_of(w);
  out.alpha_new = b[8];
  out.alpha_old = b[9];
  for (int k = 0; k < 3; ++k) { out.inner[k] = b[0xA + k]; out.outer[k] = b[0xE + k]; }
  return true;
}

// lbvector.c's sine and cosine (quintic approximations over -pi..pi) and its rotation about a unit axis.
float lb_sin(float a) {
  if (a > kPi) a -= 2 * kPi;
  else if (a < -kPi) a += 2 * kPi;
  return 0.9878619909286499f * a - 0.15527099370956421f * a * a * a + 0.0056429998949170113f * a * a * a * a * a;
}
float lb_cos(float a) { return lb_sin(a + kHalfPi); }
void rotate_about_unit_axis(float v[3], const float axis[3], float angle) {
  const float len_yz = std::sqrt(axis[1] * axis[1] + axis[2] * axis[2]);
  const float s = lb_sin(angle), c = lb_cos(angle);
  float uy = 0, uz = 0, x, y, z;
  if (len_yz > 1e-10f) {
    uy = axis[2] / len_yz; uz = axis[1] / len_yz;
    x = v[0]; y = v[1] * uy - v[2] * uz; z = v[1] * uz + v[2] * uy;
  } else { x = v[0]; y = v[1]; z = v[2]; }
  const float x2 = x * len_yz - z * axis[0], z2 = x * axis[0] + z * len_yz;
  const float x3 = x2 * c - y * s, y3 = x2 * s + y * c;
  x = x3 * len_yz + z2 * axis[0]; y = y3; z = -x3 * axis[0] + z2 * len_yz;
  if (len_yz > 1e-10f) { v[0] = x; v[1] = y * uy + z * uz; v[2] = -y * uz + z * uy; }
  else { v[0] = x; v[1] = y; v[2] = z; }
}

// Fox's Fire Fox heading (rotateModel: atan2 of its velocity, x along its facing), from where the
// replay has it a frame apart. In the air its own velocity says it (Slippi 3.5+): along a wall it is moved another way
// than it heads.
float flight_angle(const replay::Frames& fr, int port, int follower, int32_t frame) {
  for (int32_t f = frame; f > frame - 40; --f) {
    const replay::FighterFrame* a = fr.at(port, follower, f);
    const replay::FighterFrame* b = fr.at(port, follower, f - 1);
    if (!a || !b || (a->action != kFxHi && a->action != kFxAirHi)) break;
    if (a->airborne && a->air_vx * a->air_vx + a->air_vy * a->air_vy > 1e-6f) return std::atan2(a->air_vy, a->air_vx * a->facing);
    const float dx = a->x - b->x, dy = a->y - b->y;
    if (dx * dx + dy * dy > 1e-6f) return std::atan2(dy, dx * a->facing);
  }
  return kHalfPi;
}

// A joint's first child and next sibling, in the model's tree order.
int child_of(const HsdModel& m, int j) {
  if (j < 0) return -1;
  const auto& js = m.joints();
  for (size_t i = (size_t)j + 1; i < js.size(); ++i) if (js[i].parent == j) return (int)i;
  return -1;
}
int next_of(const HsdModel& m, int j) {
  if (j < 0) return -1;
  const auto& js = m.joints();
  for (size_t i = (size_t)j + 1; i < js.size(); ++i) if (js[i].parent == js[(size_t)j].parent) return (int)i;
  return -1;
}
void hide_tree(HsdModel& m, int j) {
  if (j < 0) return;
  auto& js = m.joints();
  for (size_t i = (size_t)j; i < js.size(); ++i) {
    int p = (int)i;
    while (p >= 0 && p != j) p = js[(size_t)p].parent;
    if (p == j) js[i].hidden = true;
  }
}

// The blaster's joints over a shot and the barrel's travel (itfoxblaster.c's tables).
const float kRecoilZ[14] = {0.0f, -0.51f, -1.02f, -1.53f, -1.39f, -1.251f, -1.112f, -0.973f, -0.834f, -0.695f, -0.556f, -0.417f, -0.278f, -0.139f};
const float kRecoilScale[14] = {0.5f, 0.5f, 1.75f, 3.0f, 2.375f, 1.75f, 1.125f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
const float kRecoilRotX[14] = {0.0f, -42.0f, -20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
const float kBarrelY[5] = {-0.425f, -0.595f, -0.765f, -0.935f, -0.85f};

bool is_laser(int kind) { return kind == 0x36 || kind == 0x37; }
bool is_blaster(int kind) { return kind == 0x4A || kind == 0x4B; }
bool is_illusion(int kind) { return kind == 0x38 || kind == 0x39; }
bool is_parasol(int kind) { return kind == 0x67; }   // Peach's (it_802BDA64)
bool is_turnip(int kind) { return kind == 0x63; }    // it_802BD4AC (99 from her down special)
bool is_toad(int kind) { return kind == 0x68; }      // it_802BDE18 (104 from her neutral special)
bool is_spore(int kind) { return kind == 0x6F; }     // it_802BE214 (111: Toad's spores)
// The common items drawn (Peach's rarer pulls, ftPe 8011CE48): what each state of theirs plays (its
// logic table's animation, -1 none: Bob-omb 803F54D8, Mr. Saturn 803F55D0, Beam Sword 803F5800),
// which states are held (PickedUp's) and which fly turning (Thrown's).
struct CommonItem { int kind; int anim[13]; uint32_t held, thrown; int explode; };
constexpr CommonItem kCommonItems[] = {
    {0x06, {-1, -1, 0, 0, 6, 4, 4, 1, 4, 2, 5, 3, -1}, (1u << 7) | (1u << 8), (1u << 9) | (1u << 10), 11},   // Bob-omb
    {0x07, {-1, 0, 2, -1, 3, 1, -1, -1, -1, 0, -1, 3, -1}, 1u << 4, 1u << 5, -1},                              // Mr. Saturn
    {0x0C, {0, 0, 0, 1, 0, -1, -1, -1, -1, -1, -1, -1, -1}, 1u << 2, 1u << 3, -1},                              // Beam Sword
};
const CommonItem* common_item(int kind) {
  for (const CommonItem& c : kCommonItems) if (c.kind == kind) return &c;
  return nullptr;
}
int owner_kind(int item_kind) {
  switch (item_kind) {
    case 0x36: case 0x38: case 0x4A: return kFox;
    case 0x37: case 0x39: case 0x4B: return kFalco;
    case 0x63: case 0x67: case 0x68: case 0x6F: return kPeach;
    default: return -1;
  }
}

// A held item's joint in its holder's hand: the hand's place and orientation, the item joint's own
// size kept (as FighterModel holds its article).
Mtx34 held_at(const Mtx34& own, const Mtx34& hw) {
  Mtx34 pin;
  for (int k = 0; k < 3; ++k) {
    float hm = 0, om = 0;
    for (int rr = 0; rr < 3; ++rr) { hm += hw.m[rr][k] * hw.m[rr][k]; om += own.m[rr][k] * own.m[rr][k]; }
    hm = std::sqrt(hm); om = std::sqrt(om);
    const float k2 = hm > 1e-10f ? om / hm : 0.0f;
    for (int rr = 0; rr < 3; ++rr) pin.m[rr][k] = hw.m[rr][k] * k2;
  }
  for (int rr = 0; rr < 3; ++rr) pin.m[rr][3] = hw.m[rr][3];
  return pin;
}

// GX for the sword trail: positions and colours sent directly (vertex format slot 2, as the
// particles use it).
constexpr uint32_t kVat = 2;
uint32_t cenv(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return d | (c << 4) | (b << 8) | (a << 12) | (1u << 19); }
uint32_t aenv(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return (d << 4) | (c << 7) | (b << 10) | (a << 13) | (1u << 19); }
}  // namespace

namespace {
constexpr int kGuardOnState = 178, kGuardState = 179, kGuardSetOffState = 181, kGuardReflectState = 182;
constexpr int kYoshiKind = 14;   // Yoshi's shield is his egg: none of the bubble's pose
constexpr int kPeachKind = 9, kPeFloat = 341;   // Peach (internal kind) and her float state
// The action an action's animation running out leads to, where it is a fixed one (its _Anim
// callback), -1 where it isn't known here.
int anim_end_successor(int a) {
  switch (a) {
    case 0xB7: return 0xB8;   // DownBoundU -> DownWaitU
    case 0xBF: return 0xC0;   // DownBoundD -> DownWaitD
    case 0xFC: return 0xFD;   // CliffCatch -> CliffWait
    case 0x27: return 0x28;   // Squat -> SquatWait
    case 0xB2: return 0xB3;   // GuardOn -> Guard
    case 0xD9: return 0xD8;   // CatchAttack -> CatchWait
    case 0x39: return 0x28;   // AttackLw3 -> SquatWait
    case 0x57: case 0x58: case 0x59: case 0x5A: case 0x5B: return 0x26;   // DamageFly -> DamageFall
    case 0x12: case 0x2A: case 0x2B: case 0xB4: case 0xE9: case 0xEA: case 0xEB: return 0x0E;   // Turn, a landing, GuardOff, a roll or dodge -> Wait
    default: break;
  }
  // An attack on the ground or an aerial's landing -> Wait, whose input can start the next action the same frame.
  // (And a getup, a tech or a throw, and the ways up from a ledge.)
  if ((a >= 0x2C && a <= 0x2E) || (a >= 0x32 && a <= 0x40) || (a >= 0x46 && a <= 0x4A)) return 0x0E;
  if ((a >= 0xBA && a <= 0xBD) || (a >= 0xC2 && a <= 0xC5) || (a >= 0xC7 && a <= 0xC9) || (a >= 0xDB && a <= 0xDE) || (a >= 0xFE && a <= 0x103)) return 0x0E;
  return -1;
}

bool guarding(int a) { return a == kGuardOnState || a == kGuardState || a == kGuardSetOffState || a == kGuardReflectState; }

// The shield's tilt (ftCo_80091BC4) at `frame`: its angle (x8, +10 degrees) and how far it leans
// (x4), smoothed each frame of GuardOn, Guard and GuardReflect from the stick since GuardOn reset
// them (ftCo_800921DC: 10 and 0).
void shield_tilt(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, float& deg, float& mag) {
  deg = 10.0f;
  mag = 0.0f;
  // Back to where the shield went up (ftCo_800921DC: the angle and the tilt start again), stepped
  // on each frame from there, that one too (its ftCo_80091E78).
  auto entered = [&](int32_t g) {
    const replay::FighterFrame* x = fr.at(port, follower, g);
    const replay::FighterFrame* p = fr.at(port, follower, g - 1);
    if (!x || !guarding(x->action)) return false;
    if (!p || !guarding(p->action)) return true;   // (GuardReflect at once, or struck in the frame it went up, too)
    if (x->action == kGuardOnState) return p->action != kGuardOnState;
    return x->action == kGuardReflectState && p->action != kGuardReflectState && p->action != kGuardOnState;   // ftCo_80093A50
  };
  int32_t start = frame;
  for (int n = 0; n < 1200; ++n) {
    const replay::FighterFrame* p = fr.at(port, follower, start - 1);
    const replay::FighterFrame* x = fr.at(port, follower, start);
    if (!x || !guarding(x->action) || entered(start) || !p || !guarding(p->action)) break;
    --start;
  }
  const float k = model.common_value(0x44C, 0.0f);
  for (int32_t f = start; f <= frame; ++f) {
    const replay::FighterFrame* x = fr.at(port, follower, f);
    if (!x) break;
    const bool first = entered(f);
    if (first) { deg = 10.0f; mag = 0.0f; }
    // Shield stun: the tilt waits (its first frame still steps: the hit comes after the frame's
    // animation step, which was the shield's).
    if (x->action == kGuardSetOffState && !first) {
      const replay::FighterFrame* b = fr.at(port, follower, f - 1);
      if (f == start || !b || b->action == kGuardSetOffState || !guarding(b->action)) continue;
    }
    // The stick as the step sees it: the frame's own as the shield goes up (ftCo_800921DC, from
    // the action's interrupt), the frame before's after that (the animation step runs before the
    // frame's stick is read: the state logs' x4 and x8 on every frame).
    const replay::FighterFrame* in = first ? x : fr.at(port, follower, f - 1);
    if (!in) in = x;
    // lb_8000D008: 0 with the stick at rest, straight up or down with no sideways push.
    const float sx = in->stick_x * x->facing, sy = in->stick_y;
    const bool x0 = sx < 0.00001f && sx > -0.00001f, y0 = sy < 0.00001f && sy > -0.00001f;
    float a = x0 ? (y0 ? 0.0f : (sy < 0.0f ? -0.5f * kPi : 0.5f * kPi)) : std::atan2(sy, sx);
    if (a < 0) a += 2.0f * kPi;
    float sd = a * (180.0f / kPi);
    sd = std::clamp(sd, 0.0f, 359.0f);
    float gd = deg - 10.0f;
    float d = sd - gd;
    if (d > 180.0f) d -= 360.0f;
    else if (d < -180.0f) d += 360.0f;
    const float sm = d * k + gd;
    if (sm > 360.0f) gd = sm - 360.0f;
    else { gd = sm; if (gd < 0) gd += 360.0f; }
    deg = 10.0f + gd;
    const float m = std::min(1.0f, std::sqrt(in->stick_x * in->stick_x + in->stick_y * in->stick_y));
    mag += k * (m - mag);
  }
}

// MatchShared::item_attr0: 0x80 a heavy item, the low three bits how a hand holds it (itGetHoldKind).

bool thrown(int action) { return action >= 0xEF && action <= 0xF3; }
// On Donkey Kong's shoulder and thrown from there (ShoulderedWait to ShoulderedTurn, ThrownFF to
// ThrownFLw: ftCo_Shouldered.c): held and animated as a thrown fighter is, by his cargo states.
bool carried(int action) { return action >= 266 && action <= 274; }
// Whether fighter `o` is the one throwing (or carrying) a fighter in `action`.
bool throws(const replay::FighterFrame& o, int action) {
  if (carried(action)) return o.character == 3 && o.action >= 351 && o.action <= 368;   // Donkey Kong: ThrowFWait0 to ThrowAirFLw
  return o.action >= 0xDB && o.action <= 0xDE;   // ThrowF, B, Hi, Lw
}   // ThrownF, B, Hi, Lw, LwWomen

// Who throws (port, follower) at `frame`: of the fighters in a throw then, the one whose throw
// began nearest the thrown action's beginning. (Both Ice Climbers can be in a throw at once, only
// one of them holding the victim: the motion and its flags are that one's, Fighter_ChangeMotionState's
// arg3, and Nana's differ from Popo's.)
bool thrower_of(const replay::Frames& fr, int port, int follower, int32_t frame, int* tp, int* te) {
  const replay::FighterFrame* me = fr.at(port, follower, frame);
  if (!me) return false;
  auto began = [&](int p, int e) {
    const replay::FighterFrame* c = fr.at(p, e, frame);
    int32_t g = frame;
    for (int n = 0; n < 600 && g - 1 >= fr.first; ++n) {
      const replay::FighterFrame* x = fr.at(p, e, g - 1);
      if (!x || x->action != c->action) break;
      --g;
    }
    return g;
  };
  const int32_t mine = began(port, follower);
  int32_t best = INT32_MAX;
  for (int pe = 0; pe < 8; ++pe) {
    const int p = pe / 2, e = pe % 2;
    if (p == port) continue;
    const replay::FighterFrame* o = fr.at(p, e, frame);
    if (!o || !throws(*o, me->action)) continue;
    const int32_t d = std::abs(began(p, e) - mine);
    if (d < best) { best = d; *tp = p; *te = e; }
  }
  return best != INT32_MAX;
}

int held_item_kind(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame);
float motion_rate(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, const replay::FighterFrame& c);

// The fighter's animation at `frame`: its own, or (thrown) the thrower's for the state
// (Fighter_ChangeMotionState's arg3: the thrower's motion table and AJ file).
bool pose_motion(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  // Yoshi holding his shield (GuardHold: no animation) has his joints put back as his model has
  // them (ftYs_Shield's ftAnim_8006FA58 from TransN on), inside the egg.
  if (f.character == kYoshiKind && f.action == 342) { model.pose_model(); return true; }
  // An action without an animation (Entry, EntryEnd...: its motion -1) leaves the joints as they
  // were: the last animated frame before it (or, at the very start, the first one after it).
  if (f.action > 0x0B && model.motion_of(f.action) < 0) {
    auto animated = [&](int32_t g) -> const replay::FighterFrame* {
      const replay::FighterFrame* x = fr.at(port, follower, g);
      return x && x->character == f.character && x->action > 0x0B && model.motion_of(x->action) >= 0 ? x : nullptr;
    };
    for (int32_t g = frame - 1; g >= frame - 600; --g) {
      const replay::FighterFrame* x = fr.at(port, follower, g);
      if (!x || x->character != f.character || x->action <= 0x0B) break;
      if (!animated(g)) continue;
      // ReboundStop (a clank: ftCo_80099D9C, from the hit detection) begins after the frame's
      // animation step: the joints are the action's before it, one step on (none when hitlag still
      // held it: more than its last frame of it left, the animation did not play).
      if (f.action == 0xED && !(x->hitlag > 1.0f)) {
        replay::FighterFrame q = *x;
        q.action_frame += motion_rate(model, fr, port, follower, g, *x);
        return pose_motion(model, fr, port, follower, g, q);
      }
      return pose_motion(model, fr, port, follower, g, *x);
    }
    for (int32_t g = frame + 1; g <= frame + 600; ++g) {
      const replay::FighterFrame* x = fr.at(port, follower, g);
      if (!x || x->character != f.character || x->action <= 0x0B) break;
      if (animated(g)) return model.pose_action(x->action, 0.0f);
    }
  }
  if ((thrown(f.action) || carried(f.action)) && match_shared().models) {
    int p = -1, e = 0;
    if (thrower_of(fr, port, follower, frame, &p, &e))
      if (FighterModel* owner = match_shared().models(p, e, fr.at(p, e, frame)->character)) return model.pose_action_from(*owner, f.action, f.action_frame);
  }
  // Wait and SquatWait play another animation than their state's: holding an item that is not
  // held the second way (ft_8008A348 and ftCo_SquatWait's: ftCo_8008A698, then ftCo_8008A6D8 with
  // animation 6 or 33 when the fighter has it), and Wait's idle picks (ftCo_8008A7A8). The replay
  // tells which (Slippi 3.11+); without that, the held item does.
  if (f.action == 0x0E || f.action == 0x28) {
    int anim = f.anim;
    if (anim < 0 && held_item_kind(model, fr, port, follower, frame) > 0 && held_item_kind(model, fr, port, follower, frame) != 2)
      anim = f.action == 0x0E ? 6 : 33;
    if (anim >= 0 && anim != model.motion_of(f.action) && model.motion_of(f.action) >= 0 && model.pose_anim(anim, f.action_frame)) return true;
  }
  return model.pose_action(f.action, f.action_frame);
}

bool pose_raw(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame);
void feet_on_floor(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame);

// An item in a hand, by its state: Peach's turnip pulled or caught (it_802BD4AC's states 0 and 4),
// a common item picked up (CommonItem::held).
int64_t hit_key(int32_t frame, int port, int follower) { return (int64_t)frame * 8 + port * 2 + follower; }
bool item_in_hand(const replay::ItemFrame& it) {
  if (it.kind == 0x63) return it.state == 0 || it.state == 4;
  if (const CommonItem* c = common_item(it.kind)) return it.state < 32 && (c->held >> it.state) & 1u;
  return match_shared().in_hand.count(&it) != 0;
}

// The common items' states as their logic tables (it_803F14C4) set them: the state an item takes
// as it is picked up (its PickedUp logic: Item_80268E5C) and those it leaves the hand in (its
// Dropped and Thrown logic). -1: not one a fighter picks up this way. An item is in the hand from
// the frame it takes its picked-up state until it takes one it leaves in, or another owner.
struct HeldStates { int8_t pick; int8_t leave[2]; };
constexpr HeldStates kHeldStates[] = {
    {2, {4, 3}}, {2, {4, 3}}, {2, {3, 3}}, {2, {3, 3}}, {4, {6, 5}}, {2, {6, 3}}, {-1, {-1, -1}}, {4, {5, 5}},   // 0x00 Capsule ... 0x07 Mr. Saturn
    {2, {3, 3}}, {3, {4, 4}}, {-1, {-1, -1}}, {2, {3, 3}}, {2, {3, 3}}, {-1, {2, 2}}, {2, {4, 3}}, {2, {4, 3}},  // 0x08 Heart ... 0x0F Red Shell
    {2, {4, 4}}, {2, {1, 3}}, {2, {2, 2}}, {2, {3, 3}}, {2, {3, 3}}, {2, {3, 3}}, {2, {4, 3}}, {2, {4, 3}},     // 0x10 Ray Gun ... 0x17 Lip's Stick
    {2, {8, 7}}, {2, {6, 6}}, {-1, {-1, -1}}, {-1, {-1, -1}}, {2, {1, 1}}, {2, {1, 1}}, {-1, {-1, -1}}, {2, {1, 1}},   // 0x18 Fan ... 0x1F Bunny Hood
    {2, {1, 1}}, {2, {1, 1}}, {2, {3, 3}},   // 0x20 Metal Box, Cloaking Device, Poké Ball
};
void index_items_in_hand(const replay::Frames& fr, int32_t from, int32_t to) {
  std::map<uint32_t, int>& holder = match_shared().holder;
  if (from <= fr.first) { match_shared().in_hand.clear(); holder.clear(); }
  for (int32_t f = std::max(from, fr.first); f <= to && (size_t)(f - fr.first) < fr.items.size(); ++f) {
    for (const replay::ItemFrame& it : fr.items[(size_t)(f - fr.first)]) {
      if (it.kind >= sizeof kHeldStates / sizeof kHeldStates[0] || common_item(it.kind)) continue;
      const HeldStates& h = kHeldStates[it.kind];
      auto at = holder.find(it.spawn);
      if (at != holder.end() && (it.owner != at->second || it.state == h.leave[0] || it.state == h.leave[1])) { holder.erase(at); at = holder.end(); }
      if (at == holder.end() && h.pick >= 0 && it.state == h.pick && it.owner >= 0 && it.owner < 4) at = holder.emplace(it.spawn, it.owner).first;
      if (at != holder.end()) match_shared().in_hand.insert(&it);
    }
  }
}

// The hand that holds an item takes the pose for the way the item is held (Fighter_OnItemPickup:
// ftAnim_80070FB4 keeps the pose's number by itGetHoldKind, ftAnim_ApplyPartAnim poses the hand's
// joints with it and keeps them out of the motion's animation). The pose is put on as the item is
// caught, and again as each action begins (Fighter_ChangeMotionState: ftAnim_80070E74); an item made
// in the hand (Peach's pull) gets it from the next action. An action's script takes it off when it
// hides the item and puts it back when it shows it (event 35, ftAction_80071F34), and letting go
// of the item takes it off (Fighter_OnItemDrop).
// A fighter's own item held in the hand, and its attributes' first byte (the way it is held): Link's
// and Young Link's bomb (ftLk_Init_OnLoad: article 0 of ftData +0x48, its item kind the fighter's
// own attribute +0x48), in the hand in its state 0 (the state logs: held on every such frame and
// on no other).
bool own_item_in_hand(const FighterModel& model, const replay::ItemFrame& it, uint8_t* attr0) {
  if (model.kind() != 6 && model.kind() != 20) return false;
  if (it.kind != model.own_int(0x48, -1) || it.state != 0) return false;
  const Archive& d = model.data();
  uint32_t ft = 0, list = 0, art = 0, attr = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 0x48, &list) || !d.pointer(list, &art) || !d.pointer(art, &attr)) return false;
  const uint8_t* b = d.bytes(attr, 1);
  if (!b) return false;
  if (attr0) *attr0 = b[0];
  return true;
}

// The way the item in the fighter's hand is held (itGetHoldKind: its attributes' first byte, the
// low three bits), 0 with none (or a heavy one, carried).
int held_item_kind(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame) {
  if (follower || frame < fr.first || (size_t)(frame - fr.first) >= fr.items.size()) return 0;
  for (const replay::ItemFrame& x : fr.items[(size_t)(frame - fr.first)]) {
    if (x.owner != port) continue;
    uint8_t attr0 = 0;
    if (own_item_in_hand(model, x, &attr0)) return (attr0 & 0x80u) ? 0 : (attr0 & 7u);
    if (!item_in_hand(x)) continue;
    const auto attr = match_shared().item_attr0.find(x.kind);
    if (attr == match_shared().item_attr0.end()) return 0;
    return (attr->second & 0x80u) ? 0 : (attr->second & 7u);
  }
  return 0;
}

namespace { const replay::FighterFrame* same_run(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, const replay::FighterFrame& c); }

}  // namespace

// An action's script hides the item and shows it again (event 35, ftAction_80071F34). A new action shows it, but for the
// later steps of a special, which leave it as it was (Ft_MF_SkipItemVis: Link's bow, drawn, held and fired).
bool shows_held_item(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame) {
  for (int back = 0; back < 16; ++back) {
    const replay::FighterFrame* f = fr.at(port, follower, frame);
    if (!f) return true;
    int last = -1;
    walk_script(model.data(), script_of(model, f->action), -1.0f, f->action_frame, [&](int op, const uint32_t* w, int, float) {
      if (op == 35) last = (w[0] & 0x3FFFFFFu) != 0;
    });
    if (last >= 0 || f->action < 341) return last != 0;
    const replay::FighterFrame* p = f;
    while (p && p->action == f->action && p->character == f->character) p = fr.at(port, follower, --frame);
    if (!p || p->action < 341 || p->character != f->character) return true;
  }
  return true;
}
bool held_item_shown(const FighterModel& model, const replay::Frames& fr, const replay::ItemFrame& it, int32_t frame) {
  return !(item_in_hand(it) || own_item_in_hand(model, it, nullptr)) || shows_held_item(model, fr, it.owner, 0, frame);
}

namespace {

// The hold pose's index (ftData +0x1C slot 1) the hand shows at `frame`, -1 for none.
int hold_index(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  if (follower || frame < fr.first || (size_t)(frame - fr.first) >= fr.items.size()) return -1;
  auto item_at = [&](int32_t g, uint32_t spawn) -> const replay::ItemFrame* {
    if (g < fr.first || (size_t)(g - fr.first) >= fr.items.size()) return nullptr;
    for (const replay::ItemFrame& x : fr.items[(size_t)(g - fr.first)]) if (x.spawn == spawn) return &x;
    return nullptr;
  };
  const replay::ItemFrame* held = nullptr;
  for (const replay::ItemFrame& x : fr.items[(size_t)(frame - fr.first)])
    if (x.owner == port && (item_in_hand(x) || own_item_in_hand(model, x, nullptr))) { held = &x; break; }
  if (!held) return -1;
  uint8_t attr0 = 0;
  if (!own_item_in_hand(model, *held, &attr0)) {
    const auto attr = match_shared().item_attr0.find(held->kind);
    if (attr == match_shared().item_attr0.end()) return -1;
    attr0 = attr->second;
  }
  if (attr0 & 0x80u) return -1;
  int index = -1;
  switch (attr0 & 7u) {
    case 1: index = 1; break;
    case 2: index = 0; break;
    case 3: index = 2; break;
    case 4: index = 3; break;
    default: return -1;
  }
  // Since when it is in the hand, and whether it was there before that (picked up, not made).
  int32_t since = frame;
  for (int n = 0; n < 6000; ++n) {
    const replay::ItemFrame* b = item_at(since - 1, held->spawn);
    if (!b || b->owner != port || !(item_in_hand(*b) || own_item_in_hand(model, *b, nullptr))) break;
    --since;
  }
  const bool picked_up = item_at(since - 1, held->spawn) != nullptr;
  int32_t start = frame;
  float af = f.action_frame;
  for (int n = 0; n < 600; ++n) {
    const replay::FighterFrame* p = fr.at(port, follower, start - 1);
    if (!p || p->action != f.action || p->character != f.character || p->action_frame > af) break;
    af = p->action_frame;
    --start;
  }
  // (Link's and Young Link's bomb takes the hold within the pull, from the frame after it shows:
  // the state logs' slots and joints.)
  if (!picked_up && since >= start && (!own_item_in_hand(model, *held, nullptr) || frame <= since)) return -1;
  // Picked up: the pose is put on the animation skeleton as it is caught (Fighter_OnItemPickup,
  // ftAnim_80070C48) and reaches the joints at the next animation step (ftAnim_800707B0).
  if (picked_up && frame == since && since > start) return -1;
  // Swinging the item (SwordSwing1 to LipStickSwingDash: ftCo_800CD140) lets the pose go for the
  // swing (the fighter's OnItemDrop; OnItemPickup as it ends or is broken off): the swing's own
  // animation moves the hand.
  if (f.action >= 120 && f.action <= 143) return -1;
  return shows_held_item(model, fr, port, follower, frame) ? index : -1;
}

bool hold_item_pose(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  int index = hold_index(model, fr, port, follower, frame, f);
  // Let go of within the frame by anything but the action's own script (an item throw lets go
  // in its animation step: the hand is the animation's at once), the action going on: the hand
  // keeps the pose this frame (Fighter_OnItemDrop after the step); from the next step the motion's
  // animation (and its blend) takes the joints again.
  const bool item_throw = f.action >= 94 && f.action <= 119;   // LightThrowF ... HeavyThrowLw4
  if (index < 0 && !item_throw && !follower && frame > fr.first && (size_t)(frame - fr.first) < fr.items.size()) {
    bool in_hand = false;
    for (const replay::ItemFrame& x : fr.items[(size_t)(frame - fr.first)])
      if (x.owner == port && (item_in_hand(x) || own_item_in_hand(model, x, nullptr))) in_hand = true;
    const replay::FighterFrame* p = fr.at(port, follower, frame - 1);
    if (!in_hand && p && p->action == f.action && p->character == f.character && same_run(model, fr, port, follower, frame, f))
      index = hold_index(model, fr, port, follower, frame - 1, *p);
  }
  return index >= 0 && model.pose_part_anim(1, index);
}

// Whether the hand let go of a held item at `g` other than by an item throw (see hold_item_pose).
bool hand_let_go(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g) {
  const replay::FighterFrame* c = fr.at(port, follower, g);
  const replay::FighterFrame* p = fr.at(port, follower, g - 1);
  if (follower || !c || !p || (c->action >= 94 && c->action <= 119) || g <= fr.first || (size_t)(g - fr.first) >= fr.items.size()) return false;
  for (const replay::ItemFrame& x : fr.items[(size_t)(g - fr.first)])
    if (x.owner == port && (item_in_hand(x) || own_item_in_hand(model, x, nullptr))) return false;
  return hold_index(model, fr, port, follower, g - 1, *p) >= 0;
}

// A thrown fighter hangs from its thrower: its XRotN is held at the thrower's TransN2 joint (part
// 0x34) by a position constraint (ftCo_800DB368: lb_8000C1C0), and the fighter's own position is
// worked back from there (ftCo_800DE508: XRotN's place less Fighter x1A70, the joint's offset in
// the model as loaded, not scaled). So over the replay's position XRotN stands at that offset, and
// as deep as the thrower's joint is. Checked against the state logs: the joint's place in the
// world is the thrower's joint's on every thrown frame.
void hold_thrown(FighterModel& model, const replay::Frames& fr, int port, int32_t frame) {
  HsdModel& m = model.model();
  const int xrot = model.common_bone(2);
  if (xrot <= 0 || (size_t)xrot >= m.pose().size() || model.scale() <= 0.0f) return;
  static thread_local bool busy = false;
  float depth = 0.0f;
  if (match_shared().models && !busy) {
    for (int once = 0; once < 1; ++once) {
      const replay::FighterFrame* me = fr.at(port, 0, frame);
      int mine = 0;
      if (!me || !(thrown(me->action) || carried(me->action))) { me = fr.at(port, 1, frame); mine = 1; }   // (a second fighter thrown)
      int p = -1, e = 0;
      if (!me || !thrower_of(fr, port, mine, frame, &p, &e)) continue;
      const replay::FighterFrame* o = fr.at(p, e, frame);
      FighterModel* owner = match_shared().models(p, e, o->character);
      if (!owner || owner == &model) continue;
      const int hold = owner->common_bone(0x34);
      if (hold <= 0 || (size_t)hold >= owner->model().joints().size()) break;
      // The thrower as it stands this frame, its model left as it was (it may already be posed
      // for drawing, its cape or dress swung).
      const std::vector<HsdModel::Joint> joints = owner->model().joints();
      const std::vector<HsdModel::Srt> pose = owner->model().pose(), shown = owner->shown_pose;
      const int32_t shown_frame = owner->shown_frame;
      const int shown_character = owner->shown_character;
      busy = true;
      if (pose_raw(*owner, fr, p, e, frame)) depth = owner->model().joints()[(size_t)hold].world.m[2][3];
      busy = false;
      owner->model().joints() = joints;
      owner->model().pose() = pose;
      owner->shown_pose = shown;
      owner->shown_frame = shown_frame;
      owner->shown_character = shown_character;
      break;
    }
  }
  // Where the constraint puts it, in its parent's space (the animation may scale TransN: Marth's
  // throws do).
  const HsdModel::Joint& bind = m.joints()[(size_t)xrot];
  const int parent = bind.parent;
  if (parent < 0) return;
  const HsdModel::Srt& top = m.pose()[0];
  const float turn = top.rot[1] < 0.0f ? -1.0f : 1.0f;   // the top joint's quarter turn
  const float target[3] = {top.pos[0] + turn * bind.pos[2], top.pos[1] + bind.pos[1], depth};
  float local[3];
  m.joints()[(size_t)parent].world.inverse().apply(target, local);
  std::memcpy(m.pose()[(size_t)xrot].pos, local, sizeof local);
  model.recompute();
}

// ---- Blending between motions (ftAnim_8006EBE8 / ftAnim_8006E9B4)
// A motion that begins with blend frames B plays on a second skeleton; each frame the shown joints
// move toward it by rate / (rate + B - elapsed) (elapsed: the frames played, rate a frame), all the
// way once elapsed reaches B. B is the motion's own (Fighter x28: ftData +0x10) for every state the
// state logs show but Rebirth (-1: none). A motion begins with an action, or again within one (Wait's
// idle picks: its timer back to 0), or with another animation (the replay's, Slippi 3.11+).
namespace {
// The action's frame going back means it began again, unless its animation loops by itself (its
// AObjs: the motion's flags 0x40000000, x594_b1_loop), which turns the frame back without a change.
const replay::FighterFrame* same_run(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, const replay::FighterFrame& c) {
  const replay::FighterFrame* p = fr.at(port, follower, g - 1);
  if (!p || p->action != c.action || p->character != c.character) return nullptr;
  if (c.action_frame + 1e-3f < p->action_frame && !model.motion_loops(c.anim >= 0 ? c.anim : model.motion_of(c.action))) return nullptr;
  if (c.anim >= 0 && p->anim >= 0 && c.anim != p->anim) return nullptr;
  return p;
}
// Frozen in hitlag: the animation isn't played (no Fighter_procAnim), the joints stay.
// (An action that changes within hitlag, hit again, shows its new motion at once.)
bool anim_frozen(const replay::FighterFrame& c, const replay::FighterFrame* p) {
  return p && p->action == c.action && std::fabs(c.action_frame - p->action_frame) < 1e-4f && p->hitlag > 0;
}
float anim_rate(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, const replay::FighterFrame& c) {
  if (const replay::FighterFrame* p = same_run(model, fr, port, follower, g, c))
    if (c.action_frame > p->action_frame) return c.action_frame - p->action_frame;
  if (const replay::FighterFrame* n = fr.at(port, follower, g + 1))
    if (same_run(model, fr, port, follower, g + 1, *n) && n->action_frame > c.action_frame) return n->action_frame - c.action_frame;
  return 1.0f;
}
}  // namespace
float motion_rate(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, const replay::FighterFrame& c) {
  return anim_rate(model, fr, port, follower, g, c);
}
namespace {
// The rate the animation of the action shown at g plays on at g + 1. A walk sets it in its own
// callback each frame (ftCo_Walk_Anim: ftWalkCommon_800DFDDC), after the frame's step: the ground
// speed it has then (the replay's of g - 1) over its pace's attribute (co_attrs +0x0C, +0x10,
// +0x14: slow_walk_max, mid_walk_point, fast_walk_min), 0 when it moves against the way it
// faces. (The state logs' rate: every walk frame but its first, where it is still 1.) Replays without the ground speed (before
// Slippi 3.5) keep the rate of the frame before.
float rate_after(const FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, const replay::FighterFrame& c) {
  if (c.action >= 0x0F && c.action <= 0x11) {
    // (Begun at g, or changed its pace there: still 1, the walk's callback first sets it after.)
    if (!same_run(model, fr, port, follower, g, c)) return 1.0f;
    const replay::FighterFrame* b = fr.at(port, follower, g - 1);
    const float pace = model.attribute(0x0C + 4 * (c.action - 0x0F), 0.0f);
    if (b && b->character == c.character && b->ground_vx != 0.0f && pace > 0.0f)
      return b->ground_vx * c.facing <= 0.0f ? 0.0f : std::fabs(b->ground_vx) / pace;
  }
  return anim_rate(model, fr, port, follower, g, c);
}
}  // namespace
namespace {
// The falls with leans (ftCo_Fall_Anim, ftCo_FallAerial_Anim, ftCo_FallSpecial_Anim).
bool fall_motion(int action) { return action >= 29 && action <= 37; }
// carry_on works out a fall one frame further than the replay has it: that frame's record.
struct CarriedFrame { const replay::FighterFrame* f = nullptr; int32_t frame = 0; int port = -1, follower = -1; };
thread_local CarriedFrame g_carried;
float motion_blend_of(FighterModel& model, const replay::FighterFrame& f, const replay::FighterFrame* before) {
  if (f.action == 0x0C) return 0.0f;   // Rebirth (ftCo_Rebirth_Enter passes -1)
  // Peach's parasol opening out of her up special blends in over 10 frames (ftCo_800CEFE0, from
  // ftpeachspecialhi.c; opened any other way it does not: ft_800CEF08).
  if (f.character == kPeachKind && f.action == 369 && before && before->character == kPeachKind && before->action >= 361 && before->action <= 364) return 10.0f;
  // Ness falling out of his PK Thunder flight: over as many frames as his data says (ftCo_800969D8, ftnessspecialhi.c).
  if (f.character == 8 && f.action == 0x23 && before && before->character == 8 && before->action >= 341) return model.own_value(0x6C, 0.0f);
  return model.motion_blend(f.anim >= 0 ? f.anim : model.motion_of(f.action));
}
constexpr int32_t kBlendLook = 256;   // a motion begun longer ago than this has blended in
// This frame's blend weights (one, or two on a motion's first frame when it starts past frame 0:
// Fighter_ChangeMotionState runs ftAnim_8006E9B4 twice then), 1 when not blending; false when frozen.
bool blend_weights(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g, float t[3], int& n) {
  const replay::FighterFrame* c = fr.at(port, follower, g);
  n = 0;
  if (!c) return true;
  if (anim_frozen(*c, fr.at(port, follower, g - 1))) return false;
  int32_t s = g;
  while (g - s < kBlendLook) {
    const replay::FighterFrame* x = fr.at(port, follower, s);
    if (!x || !same_run(model, fr, port, follower, s, *x)) break;
    --s;
  }
  const replay::FighterFrame* first = fr.at(port, follower, s);
  const float B = (first && g - s < kBlendLook) ? motion_blend_of(model, *first, fr.at(port, follower, s - 1)) : 0.0f;
  if (B <= 0.0f) { t[0] = 1.0f; n = 1; return true; }
  float elapsed = 0.0f;
  for (int32_t k = s; k <= g; ++k) {
    const replay::FighterFrame* x = fr.at(port, follower, k);
    if (!x) continue;
    if (k > s && anim_frozen(*x, fr.at(port, follower, k - 1))) continue;
    float r = anim_rate(model, fr, port, follower, k, *x);
    // A fall blending in plays on the animation skeleton, and once its lean is picked the skeleton
    // is played twice a frame (the blend's step and ftCo_800CC988), so the replay's frame goes up
    // by 2. The blend counts the skeleton's rate (lbGetJObjFramerate), which the pick sets to 1
    // (ftAnim_8006EDD0): the state logs' blend count goes up by 1 a frame.
    if (fall_motion(x->action)) r = 1.0f;
    // A walk begins (and changes between slow, middle and fast) at a rate of 1: its own rate, by
    // its speed, is set after the first step (ftWalkCommon_800DFCA4, then ftWalkCommon_800DFDDC).
    const bool walk_begins = k == s && x->action >= 0x0F && x->action <= 0x11;
    if (walk_begins) r = 1.0f;
    // (A walk changing its pace starts partway into the new animation and its change steps the
    // animation once more, ftAnim_8006EBA4: three steps on its first frame. The state logs' blend
    // counts: 3, 4, then by the walk's rate.)
    const replay::FighterFrame* walked = walk_begins ? fr.at(port, follower, k - 1) : nullptr;
    const bool pace = walked && walked->action >= 0x0F && walked->action <= 0x11 && walked->action != x->action;
    const int steps = (k == s && x->action_frame > 0.0f) ? (pace ? 3 : 2) : 1;
    for (int i = 0; i < steps; ++i) {
      elapsed += r;
      const float w = elapsed >= B ? 1.0f : r / (r + (B - elapsed));
      if (k == g) t[n++] = w;
    }
  }
  if (n == 0) { t[0] = 1.0f; n = 1; }
  return true;
}
// The weight the motion shown at g would blend in with one frame more: Fighter_procAnim plays the
// animation on before any callback can change the action, so a new motion blends from that.
float next_weight(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g) {
  const replay::FighterFrame* c = fr.at(port, follower, g);
  if (!c) return 1.0f;
  int32_t s = g;
  while (g - s < kBlendLook) {
    const replay::FighterFrame* x = fr.at(port, follower, s);
    if (!x || !same_run(model, fr, port, follower, s, *x)) break;
    --s;
  }
  const replay::FighterFrame* first = fr.at(port, follower, s);
  const float B = (first && g - s < kBlendLook) ? motion_blend_of(model, *first, fr.at(port, follower, s - 1)) : 0.0f;
  if (B <= 0.0f) return 1.0f;
  float elapsed = 0.0f, r = 1.0f;
  for (int32_t k = s; k <= g; ++k) {
    const replay::FighterFrame* x = fr.at(port, follower, k);
    if (!x) continue;
    if (k > s && anim_frozen(*x, fr.at(port, follower, k - 1))) continue;
    r = fall_motion(x->action) ? 1.0f : anim_rate(model, fr, port, follower, k, *x);   // (see blend_weights)
    elapsed += (k == s && x->action_frame > 0.0f) ? 2.0f * r : r;
  }
  r = fall_motion(c->action) ? 1.0f : rate_after(model, fr, port, follower, g, *c);
  elapsed += r;
  return elapsed >= B ? 1.0f : r / (r + (B - elapsed));
}
}  // namespace

// The model posed as shown at g - 1, taken on to how it stands when an action changes at g:
// Fighter_procAnim plays the animation on a frame (and on in its own blend) before any callback can
// change the action, so a new motion (or the guard pose) starts from that. Not when held in hitlag.
void restore_parts(FighterModel& model, std::vector<HsdModel::Srt>& pose, int32_t g) {
  const auto* kept = model.part_kept_frame == g - 1 ? &model.part_kept : model.part_before_frame == g - 1 ? &model.part_before : nullptr;
  if (!kept) return;
  for (const auto& k : *kept)
    if (k.first > 0 && (size_t)k.first < pose.size()) pose[(size_t)k.first] = k.second;
}

void motion_target(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f);
void motion_post(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f);
void carry_on(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g) {
  const replay::FighterFrame* c = fr.at(port, follower, g);
  const replay::FighterFrame* p = fr.at(port, follower, g - 1);
  if (!c || !p || p->character != c->character || p->hitlag > 0.0f || model.motion_of(p->action) < 0) return;
  auto& pose = model.model().pose();
  const std::vector<HsdModel::Srt> shown = pose;
  replay::FighterFrame q = *p;
  q.action_frame += rate_after(model, fr, port, follower, g - 1, *p);
  const float w = next_weight(model, fr, port, follower, g - 1);
  // The joints that swing on their own are not the animation's to move: they stay where they had swung to.
  auto keep_swung = [&] {
    if (!model.dynamics().any() || pose.size() != shown.size()) return;
    const int was = model.dynamics_frame == g - 1 ? -1 : model.motion_of(p->action);
    for (size_t j = 1; j < pose.size(); ++j) if (model.dynamics().is_dynamic((int)j, was)) pose[j] = shown[j];
  };
  if (fall_motion(p->action)) {
    // A fall's frame is its animation step and then its lean (ftCo_Fall_Anim): the next motion
    // blends from the pose after both (a landing straight into Wait, ft_8008A2BC from the fall's
    // collision callback, comes after the frame's animation).
    const auto lean = model.lean_state();
    g_carried = {&q, g, port, follower};
    motion_target(model, fr, port, follower, g, q);
    if (pose.size() == shown.size()) {
      if (w < 1.0f) model.blend_from(shown, w, model.motion_of(p->action));
      motion_post(model, fr, port, follower, g, q);
    }
    g_carried = {};
    model.set_lean_state(lean);
    if (pose.size() != shown.size()) pose = shown;
    keep_swung();
    return;
  }
  pose_motion(model, fr, port, follower, g - 1, q);
  if (pose.size() != shown.size()) { pose = shown; return; }
  if (w < 1.0f) model.blend_from(shown, w, model.motion_of(p->action));
  keep_swung();
}

// The animation's pose at `frame` (pose_motion) blended in from the pose shown the frame before:
// stepped on from the frame before when that was the last one worked out, else from the nearest
// frame back where no blend was going on (where the shown pose is the animation's own).
void blend_motions(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f);
void carry_on(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g);
void motion_target(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f);
void motion_post(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f);
void restore_parts(FighterModel& model, std::vector<HsdModel::Srt>& pose, int32_t g);

// The model parts each show at the action's frame: the defaults, as Fighter_ChangeMotionState puts
// them back when an action begins, then the action's script's model events up to its frame
// (event 31, ftAction_80071D40: a part's variant, ftParts_80074B0C; 32 the defaults again; 33 none),
// then what the characters' own code sets (ftParts_80074B0C from their states).
void model_parts(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  std::vector<int8_t> shown = model.part_defaults();
  int cmd[4] = {0, 0, 0, 0};
  std::vector<int> toggles;
  walk_script(model.data(), script_of(model, f.action), -1.0f, f.action_frame, [&](int op, const uint32_t* w, int, float) {
    if (op == 50) {   // ftAction_80072B94: a dynamics chain switched at a part
      int part = (int)(w[0] & 0x3FFFFFF);
      if (part & 0x2000000) part -= 0x4000000;
      toggles.push_back(part);
    } else if (op == 31) {
      int part = (int)((w[0] >> 19) & 0x7F), variant = (int)(w[0] & 0x7FFFF);
      if (part & 0x40) part -= 0x80;
      if (variant & 0x40000) variant -= 0x80000;
      if (part >= 0 && (size_t)part < shown.size()) shown[(size_t)part] = (int8_t)std::clamp(variant, -1, 127);
    } else if (op == 32) {
      shown = model.part_defaults();
    } else if (op == 33) {
      std::fill(shown.begin(), shown.end(), (int8_t)-1);
    } else if (op == 19) {
      cmd[(w[0] >> 24) & 3] = (int)(w[0] & 0xFFFFFF);
    }
  });
  model.dynamics().set_toggles(std::move(toggles));
  auto set = [&](size_t part, int variant) { if (part < shown.size()) shown[part] = (int8_t)variant; };
  const int a = f.action;
  switch (model.kind()) {
    case 18:   // Marth: his sword held out as the shield goes up and as it reflects (ftCo_800923B4, _800939B4)
      if (a == 178 || a == 182) set(1, 1);
      break;
    case 14:   // Yoshi: curled in his egg while he shields and takes a hit on it (ftYs_Shield_8012C1D4, _8012C600)
      if (a == 342 || a == 344) set(0, 1);
      break;
    case 5:    // Bowser's Whirling Fortress: in his shell while its command variable says (ftKp_SpecialN_80135780)
      if (a == 359 || a == 360) set(0, (cmd[a == 359 ? 2 : 1] & 1) ? 1 : 0);
      break;
    case 24:   // Mr. Game & Watch's bucket (ftGw_SpecialLw_UpdateBucketModel): held, filled to how much it has caught
      if (a >= 375 && a <= 380) {
        auto shooting = [](int x) { return x == 377 || x == 380; };
        auto catching = [](int x) { return x == 376 || x == 379; };
        int caught = 0;
        bool pouring = shooting(a);   // still pouring out what it holds
        for (int32_t g = frame; g > frame - 36000 && caught < 3; --g) {
          const replay::FighterFrame* x = fr.at(port, follower, g);
          const replay::FighterFrame* p = fr.at(port, follower, g - 1);
          if (!x || x->action <= 0x0A || x->character != f.character) break;   // a new stock empties it
          if (pouring) { if (shooting(x->action)) continue; pouring = false; }
          if (shooting(x->action)) break;   // emptied before
          if (catching(x->action) && !(p && catching(p->action))) ++caught;
        }
        set(5, 2);
        set(6, caught >= 1 ? 0 : -1);
        set(7, caught >= 2 ? 0 : -1);
        set(8, caught >= 3 ? 0 : -1);
      }
      break;
    default: break;
  }
  model.set_parts(shown);
}

// ftCo_Fall_Anim / ftCo_FallAerial_Anim / ftCo_FallSpecial_Anim (Fall, FallF, FallB, FallAerialF/B;
// FallAerial; FallSpecial, F, B): the fall
// leans with the fighter's own air speed. Each frame its animation runs (before the physics: the
// speed of the frame before) the speed over the attribute +0x6C (Fighter +0x17C), past
// ftCommonData +0x444, picks the forward or the backward lean (by the way it faces) and the weight
// x4 eases toward it by +0x448. A new pick puts its motion on the animation skeleton (x8AC) at the
// fall's frame (ftAnim_8006EDD0) and blends it in by x4 (HSD_JObjAnimAll, ftAnim_8006FE9C); then
// every frame ftCo_800CC988 plays the skeleton on a frame and blends it in by x4 again. The fall
// itself plays on the fighter's joints, unless it began blending in (x8A4 set): then it plays on
// that same skeleton, which the pick takes over, so from the pick the skeleton's lean is what the
// blend moves the joints toward (and plays two frames a frame: Fighter +0x894 shows its frame).
namespace {
struct FallLean {
  bool on = false;        // a falling state with leans
  bool blended = false;   // its motion began blending in: the fall plays on the skeleton
  float w = 0.0f;         // x4 after this frame's step
  int skel = -1;          // the skeleton's motion after this frame's step
  int skel_before = -1;   // and before it
  bool picked = false;    // picked this frame
  float next = 0.0f;      // not blended: the frame ftCo_800CC988 plays the skeleton at this frame
  int32_t picked_at = INT32_MIN;   // the last frame a lean was picked
  int32_t start = 0;               // the fall's first frame
};
bool fall_ids(int action, int ids[3]) {
  switch (action) {
    case 29: case 30: case 31: case 33: case 34: ids[0] = 20; ids[1] = 21; ids[2] = 22; return true;
    case 32: ids[0] = 23; ids[1] = 24; ids[2] = 25; return true;
    case 35: case 36: case 37: ids[0] = 26; ids[1] = 27; ids[2] = 28; return true;   // ftCo_FallSpecial_Anim
    default: return false;
  }
}
FallLean fall_lean_at(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  FallLean L;
  auto at = [&](int32_t g) {
    if (g_carried.f && g == g_carried.frame && port == g_carried.port && follower == g_carried.follower) return g_carried.f;
    return fr.at(port, follower, g);
  };
  int ids[3];
  if (!fall_ids(f.action, ids)) return L;
  const float max_speed = model.attribute(0x6C, 1.0f), threshold = model.common_value(0x444, 0.1f), rate = model.common_value(0x448, 0.5f);
  if (max_speed <= 0.0f) return L;
  L.on = true;
  int32_t start = frame;
  for (int n = 0; n < 600; ++n) {
    const replay::FighterFrame* p = fr.at(port, follower, start - 1);
    if (!p || p->action != f.action || p->character != f.character) break;
    --start;
  }
  const replay::FighterFrame* first = fr.at(port, follower, start);
  L.blended = first && motion_blend_of(model, *first, fr.at(port, follower, start - 1)) > 0.0f;
  L.start = start;
  L.skel = L.skel_before = model.motion_of(f.action);
  for (int32_t g = start + 1; g <= frame; ++g) {
    const replay::FighterFrame* x = at(g);
    const replay::FighterFrame* p = fr.at(port, follower, g - 1);
    if (!x || !p) continue;
    L.skel_before = L.skel;
    L.picked = false;
    if (anim_frozen(*x, p)) continue;   // no ftCo_Fall_Anim
    const float ratio = std::clamp(p->air_vx / max_speed, -1.0f, 1.0f);
    const float a = std::fabs(ratio);
    int id = ids[0];
    float target = 0.0f;
    if (a > threshold) {
      id = ratio * p->facing > 0.0f ? ids[1] : ids[2];
      target = (a - threshold) / (1.0f - threshold);
    }
    L.w += rate * (target - L.w);
    if (L.w != 0.0f && id != L.skel) {
      L.skel = id;
      L.picked = true;
      L.picked_at = g;
      L.next = x->action_frame + 1.0f;
    } else {
      L.next += 1.0f;
    }
  }
  return L;
}
}  // namespace

// What the joints move toward at `frame` (before the blend between motions): the motion at its
// frame, or (a fall blending in, its lean picked) the lean on the skeleton at the skeleton's frame.
// A held item let go of in a fall that plays on the skeleton (not by a throw: after the frame's
// animation step) puts the fall's own motion back on the hand's joints there (Fighter_OnItemDrop,
// ftAnim_80070CC4 -> ftAnim_8006EED4 with the motion's tree), where the lean had been picked: from
// the next frame those joints move toward the fall's own animation, not the lean, until a lean is
// picked again. The frame it was let go of, or INT32_MIN.
bool hand_let_go(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t g);
int32_t fall_hand_released(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const FallLean& L) {
  if (!L.on || !L.blended || follower) return INT32_MIN;
  for (int32_t r = frame - 1; r > L.start && r >= L.picked_at; --r)   // (a pick that frame comes first: it is in the animation step)
    if (hand_let_go(model, fr, port, follower, r)) return r;
  return INT32_MIN;
}
// The hand's joints as the fall's own animation has them at the fall's frame, put over the pose.
void fall_own_hand(FighterModel& model, const replay::FighterFrame& f, float w) {
  const int motion = model.motion_of(f.action);
  auto& pose = model.model().pose();
  const std::vector<HsdModel::Srt> shown = pose;
  if (motion < 0 || !model.pose_anim(motion, f.action_frame) || pose.size() != shown.size()) { pose = shown; return; }
  const std::vector<HsdModel::Srt> own = pose;
  pose = shown;
  for (int b : model.part_joints(1)) {
    const int j = model.bone_joint(b);
    if (j <= 0 || (size_t)j >= pose.size()) continue;
    if (w >= 1.0f) pose[(size_t)j] = own[(size_t)j];
    else FighterModel::blend(own[(size_t)j], pose[(size_t)j], w, pose[(size_t)j]);
  }
  model.recompute();
}

void motion_target(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  const FallLean L = fall_lean_at(model, fr, port, follower, frame, f);
  if (L.on && L.blended && L.skel_before != model.motion_of(f.action)) {
    model.pose_anim(L.skel_before, f.action_frame);
    if (fall_hand_released(model, fr, port, follower, frame, L) != INT32_MIN) fall_own_hand(model, f, 1.0f);
  } else {
    pose_motion(model, fr, port, follower, frame, f);
  }
}

// What the state's animation callback then does to the joints: the fall's lean.
void motion_post(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  const FallLean L = fall_lean_at(model, fr, port, follower, frame, f);
  if (!L.on || L.w == 0.0f) return;
  if (anim_frozen(f, fr.at(port, follower, frame - 1))) { model.lean_keep(frame); return; }
  const int motion = model.motion_of(f.action);
  const float w = std::min(1.0f, L.w);
  // The fall playing on the fighter's own joints: the angles it has no track for are what the
  // mix of the frame before left there.
  if (!L.blended) {
    const replay::FighterFrame* p = fr.at(port, follower, frame - 1);
    if (p && p->action == f.action && p->character == f.character && same_run(model, fr, port, follower, frame, f)) model.lean_stale(motion, frame);
  }
  model.lean_made(frame);
  // (The hand let go of: its joints are mixed toward the fall's own animation, see motion_target.)
  const bool own_hand = fall_hand_released(model, fr, port, follower, frame, L) != INT32_MIN;
  std::vector<HsdModel::Srt> keep;
  if (own_hand) keep = model.model().pose();
  if (L.picked) {
    model.mix_anim(L.skel, f.action_frame, w, motion);
    model.mix_anim(L.skel, f.action_frame + 1.0f, w, motion);
  } else {
    model.mix_anim(L.skel, L.blended ? f.action_frame + 1.0f : L.next, w, motion);
  }
  if (own_hand && keep.size() == model.model().pose().size()) {
    auto& pose = model.model().pose();
    for (int b : model.part_joints(1)) {
      const int j = model.bone_joint(b);
      if (j > 0 && (size_t)j < pose.size()) pose[(size_t)j] = keep[(size_t)j];
    }
    fall_own_hand(model, f, w);
  }
}

// The way the model faces. The game turns it by Fighter +0x30, which takes the facing when an
// action begins and keeps it for the whole action, while the replay's facing (+0x2C) can flip
// partway: a Turn flips it on its second frame, a back throw as it lets go (the item throws count
// as one action here: the model stays turned until the throw is over). Fox and Falco's reflector
// turns (0x16C on the ground, 0x171 in the air) flip it as they begin, so the model keeps the facing
// from before. Checked against three state logs: every frame matches.
bool magnet_or_reflector_turn(const replay::FighterFrame& f) {
  if (f.character == kFox || f.character == kFalco) return f.action == 0x16C || f.action == 0x171;
  return f.character == 8 && (f.action == 0x173 || f.action == 0x178);   // Ness's PSI Magnet
}
// (ftFx_SpecialLw_Turn, and ftnessspeciallw.c's: a step round on each frame, always the same way.)
float reflector_turn_step(const FighterModel& model, const replay::FighterFrame& f) {
  if (!magnet_or_reflector_turn(f)) return 0.0f;
  const float frames = model.own_value(f.character == 8 ? 0x78 : 0x9C, 4.0f);
  return frames >= 1.0f ? -(kPi / frames) * (std::max(0.0f, f.action_frame) + 1.0f) : 0.0f;
}
float model_facing(const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  auto back_throw = [](int a) { return a == 0x5F || a == 0x65 || a == 0x69 || a == 0x6D || a == 0x71 || a == 0x75; };
  auto group = [&](int a) { return back_throw(a) ? 0x5F : a; };
  const int g0 = group(f.action);
  float facing = f.facing;
  int action = f.action;
  float af = f.action_frame, hurt = f.percent;
  const replay::FighterFrame* before = nullptr;   // the last frame of the action before this one
  for (int32_t g = frame - 1; g >= frame - 120; --g) {
    const replay::FighterFrame* p = fr.at(port, follower, g);
    if (!p || p->character != f.character) break;
    // A new action, or the same one begun again (its frame counter went back; hit again in the same damage state,
    // which can turn it round).
    const bool again = action >= 0x4B && action <= 0x5B && hurt > p->percent && af <= 1.0f;
    if (group(p->action) != g0 || (p->action == action && (p->action_frame > af || again))) { before = p; break; }
    facing = p->facing;
    action = p->action;
    af = p->action_frame;
    hurt = p->percent;
  }
  const bool reflector_turn = magnet_or_reflector_turn(f);
  if (reflector_turn && before) return before->facing;
  // A fighter's own actions that turn it around partway (the up specials steered back as they begin:
  // Samus's, Mario's, Peach's...) set the top joint's turn as they flip the facing (ftPartSetRotY
  // with the new facing, in each one's own code), so there the model faces the way the replay says.
  // (Not Kirby's and Jigglypuff's jumps, which are states of their own: their turn is jump_turn's.)
  if (f.action >= 341 && !((f.character == 4 || f.character == 15) && f.action <= 345)) return f.facing;
  return facing;
}

// The pose shown at `frame`.
bool pose_base(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame) {
  if (!pose_raw(model, fr, port, follower, frame)) return false;
  feet_on_floor(model, fr, port, follower, frame);
  return true;
}

// The animation, where it stands, and the poses the game sets over the animation.
// A thrown fighter's hips do not take the throw animation's movement as it is: each frame HipN
// moves from where it was toward the animation's place by Fighter x1A6C of the way
// (ftCo_800DE5A4: ftCommon_8007E3EC), x1A6C being the height of the fighter's own XRotN over 8.55
// (Fighter_UnkUpdateVecFromBones_8006876C), from the animation's place as the throw begins
// (ftCommon_8007E358). A small fighter's hips lag the animation, a tall one's overshoot it (Donkey
// Kong: 1.57). Frames the animation stands still on move nothing.
bool thrown_hips(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f, float out[3]) {
  HsdModel& m = model.model();
  const int hip = model.common_bone(4), xrot = model.common_bone(2);
  if (hip <= 0 || xrot <= 0 || (size_t)hip >= m.pose().size() || (size_t)xrot >= m.joints().size()) return false;
  const float rate = m.joints()[(size_t)xrot].pos[1] / 8.55f;
  if (!(rate > 0.0f) || rate > 4.0f) return false;
  int32_t start = frame;
  for (int n = 0; n < 600; ++n) {
    const replay::FighterFrame* c = fr.at(port, follower, start);
    if (!c || !same_run(model, fr, port, follower, start, *c)) break;
    --start;
  }
  bool have = false;
  float h[3] = {0, 0, 0}, last = 0.0f;
  for (int32_t g = start; g <= frame; ++g) {
    const replay::FighterFrame* x = fr.at(port, follower, g);
    if (!x || x->action != f.action) continue;
    if (have && x->action_frame == last) continue;   // the animation did not move
    if (!pose_motion(model, fr, port, follower, g, *x)) return false;
    const float* a = m.pose()[(size_t)hip].pos;
    if (!have) { std::memcpy(h, a, sizeof h); have = true; }
    else for (int k = 0; k < 3; ++k) h[k] += (a[k] - h[k]) * rate;
    last = x->action_frame;
  }
  if (have) std::memcpy(out, h, sizeof h);
  return have;
}

// A fighter on sloped ground leans with it while its action's script says so (event 52,
// ftAction_80072C6C -> ft_8008A1B8: bit 2 of the value; the motion's change puts it back): the top
// joint turns about X by the floor's angle the way the fighter faces, no further than
// ftCommonData x804 degrees; on a floor line shorter than 5 the lines next to it decide when they
// differ from it by more than 10 degrees (ft_80089B08). The floor is the stage file's line under
// the fighter: a floor the stage moves is not found, and the fighter stands straight. (The same
// event's bits 0 and 1 put the feet on the slope: feet_on_floor.)
uint32_t slope_flags(FighterModel& model, const replay::FighterFrame& f) {
  uint32_t flags = 0;
  walk_script(model.data(), script_of(model, f.action), -1.0f, f.action_frame, [&](int op, const uint32_t* w, int, float) {
    if (op == 52) flags = w[0] & 0x3FFFFFFu;
  });
  return flags;
}
int floor_under(const replay::FighterFrame& f) {
  const std::vector<StageFloor>& floors = stage_floors();
  int under = -1;
  float best = 0.75f;
  for (size_t i = 0; i < floors.size(); ++i) {
    const StageFloor& l = floors[i];
    const float lo = std::min(l.x0, l.x1), hi = std::max(l.x0, l.x1);
    if (f.x < lo - 0.01f || f.x > hi + 0.01f || hi - lo < 1e-4f) continue;
    const float y = l.y0 + (l.y1 - l.y0) * (f.x - l.x0) / (l.x1 - l.x0);
    if (std::fabs(y - f.y) < best) { best = std::fabs(y - f.y); under = (int)i; }
  }
  return under;
}
float floor_lean(FighterModel& model, const replay::FighterFrame& f, float facing) {
  const std::vector<StageFloor>& g_floors = stage_floors();
  if (g_floors.empty() || f.airborne || f.action <= 0x0B) return 0.0f;
  if (!(slope_flags(model, f) & 4u)) return 0.0f;
  auto angle_of = [&](const StageFloor& l) {
    float dx = l.x1 - l.x0, dy = l.y1 - l.y0;
    if (dx < 0.0f) { dx = -dx; dy = -dy; }   // the normal points up
    return facing * std::atan2(-dy, dx);
  };
  const int on = floor_under(f);
  const StageFloor* under = on >= 0 ? &g_floors[(size_t)on] : nullptr;
  if (!under) return 0.0f;
  float angle = angle_of(*under);
  const float dx = under->x1 - under->x0, dy = under->y1 - under->y0;
  if (std::sqrt(dx * dx + dy * dy) < 5.0f) {
    float beside = 0.0f;
    if (under->after >= 0 && (size_t)under->after < g_floors.size()) beside = angle_of(g_floors[(size_t)under->after]);
    if (under->before >= 0 && (size_t)under->before < g_floors.size()) beside = 0.5f * (angle_of(g_floors[(size_t)under->before]) + beside);
    if (std::fabs(beside - angle) > 0.17453292f) angle = beside;
  }
  const float most = 0.017453292f * model.common_value(0x804, 20.0f);
  return std::clamp(angle, -most, most);
}
// The feet put on the ground they stand on (FighterModel::plant_feet) while the action says so. Not while the fighter is
// held in hitlag: its joints are worked out again each frame then, and this is not (x2219_b5; it was on the hit's own frame).
void feet_on_floor(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame) {
  const replay::FighterFrame* f = fr.at(port, follower, frame);
  if (!f || f->airborne || f->action <= 0x0B || stage_floors().empty()) return;
  const replay::FighterFrame* b = fr.at(port, follower, frame - 1);
  if (f->hitlag > 0.0f && b && b->hitlag > 0.0f) return;
  const uint32_t legs = slope_flags(model, *f) & 3u;
  const int floor = legs ? floor_under(*f) : -1;
  if (floor < 0) return;
  model.set_feet(legs, &stage_floors(), floor);
  model.recompute();
}

// The joints the animations show and hide (FigaTree::apply_visibility), as they stand at `frame`:
// the model's own flags, then every animation played since the replay began, in order, each
// leaving what it set (a thrown fighter plays its thrower's animation: none of its own). Carried
// from the frame before when that is the one the model holds; else worked out from the start.
void joint_visibility(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame) {
  auto& joints = model.model().joints();
  int32_t from = fr.first;
  if (model.visibility_frame != INT32_MIN && model.visibility_frame <= frame && model.visibility.size() == joints.size()) {
    for (size_t j = 0; j < joints.size(); ++j) joints[j].hidden = model.visibility[j] != 0;
    from = model.visibility_frame + 1;
  } else {
    model.reset_visibility();
  }
  for (int32_t g = from; g <= frame; ++g) {
    const replay::FighterFrame* x = fr.at(port, follower, g);
    if (!x || x->action <= 0x0B || thrown(x->action)) continue;
    const int anim = x->anim >= 0 ? x->anim : model.motion_of(x->action);
    if (anim >= 0 && model.motion_has_visibility(anim)) model.motion_visibility(anim, x->action_frame);
  }
  model.visibility.resize(joints.size());
  for (size_t j = 0; j < joints.size(); ++j) model.visibility[j] = joints[j].hidden ? 1 : 0;
  model.visibility_frame = frame;
}

// An aerial jump begun with the stick held back turns the fighter around (ft_800CB6EC): the top
// joint turns 180 / n degrees a frame for n frames, from the frame the jump begins, and the facing
// flips halfway. Yoshi's jump (ftYs_JumpAerial_Enter: JumpAerialF) and the jumps of the fighters
// with several (Kirby's and Jigglypuff's JumpAerialF1...: ftCo_800D74A4); n and how far back the
// stick must be are the first two of the fighter's own attributes. The turn so far, to add to the
// way the model faced as the jump began.
// Yoshi's egg roll (his side special: ftyoshispecials.c). The egg spins on joint 3 by an angle
// the move keeps (x14), turned on each frame's animation step: a fixed step on the way up
// (Loop_2: own attribute x60) and while it turns round on the ground (Loop_1: xA0), and by its
// roll speed (x1C, times xD8) rolling on the ground and through the air (Loop_0, Loop_3). The roll
// speed is the ground speed after each frame on the ground, and what the move gives it as it
// lands from the way up, bounces (with the stick held: xBC by the stick) or leaves the ground;
// a hit slows it toward x7C (x8C in the air) by xCC. Turning round, joint 2 tips (x18, to xE4)
// and the top joint turns with the ground speed against the speed the turn began with (x10).
// A landing or a bounce squashes the top joint for four frames (the game's tables at 803CED84
// and 803CED94).
struct EggRoll { bool on = false, turning = false; float spin = 0, tip = 0, yaw = 0, sy = 1, sz = 1; };
EggRoll egg_roll(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  EggRoll out;
  auto in_move = [](int a) { return a >= 356 && a <= 363; };
  if (f.character != kYoshiKind || !in_move(f.action)) return out;
  int32_t start = frame;
  for (int n = 0; n < 2000; ++n) {
    const replay::FighterFrame* p = fr.at(port, follower, start - 1);
    if (!p || p->character != f.character || !in_move(p->action)) break;
    --start;
  }
  const float kPi2 = 2.0f * kPi, K = kPi2 / 25.0f;
  const float x60 = model.own_value(0x60, 0.0f), x7C = model.own_value(0x7C, 0.0f), x8C = model.own_value(0x8C, 0.0f), x9C = model.own_value(0x9C, 1.0f);
  const float xA0 = model.own_value(0xA0, 0.0f), xBC = model.own_value(0xBC, 0.0f), xCC = model.own_value(0xCC, 0.0f), xD8 = model.own_value(0xD8, 0.0f);
  const float xE4 = model.own_value(0xE4, 0.0f);
  float ty[4] = {0.65f, 0.7f, 0.8f, 1.0f}, tz[4] = {1.1f, 1.35f, 1.3f, 1.2f};
  { float a[4], b[4]; if (model.dol_floats(0x803CED84u, a, 4) && model.dol_floats(0x803CED94u, b, 4)) { std::memcpy(ty, a, sizeof ty); std::memcpy(tz, b, sizeof tz); } }
  float x14 = 0, x1C = 0, x10 = 0;
  int x8 = -1;
  auto wrap = [&](float& a) { while (a < 0.0f) a += kPi2; while (a > kPi2) a -= kPi2; };
  for (int32_t g = start + 1; g <= frame; ++g) {
    const replay::FighterFrame* p = fr.at(port, follower, g - 1);
    const replay::FighterFrame* c = fr.at(port, follower, g);
    if (!p || !c) continue;
    const int s = p->action, a = c->action;
    out.turning = false; out.tip = 0; out.sy = out.sz = 1;
    if (!(p->hitlag > 1.0f)) {   // (held in hitlag: nothing runs)
      // The animation step of the state the frame began in.
      if (s == 361) x14 += (kPi / 30.0f) * x60;
      else if (s == 357 || s == 362) x14 += K * (xD8 * std::fabs(x1C));
      else if (s == 358) {
        x14 += K * xA0;
        const float v = p->ground_vx, av = std::fabs(v), a10 = std::fabs(x10);
        if (a10 > 0.0f) {
          const bool with = x10 > 0.0f ? v > 0.0f : v < 0.0f;
          out.tip = std::fabs(xE4) * (av / (with ? a10 : 0.7f * a10)) - xE4;
          const float delta = with ? a10 - av : a10 + av;
          out.yaw = delta / (1.7f * a10) * kPi + (x10 > 0.0f ? 0.5f * kPi : 1.5f * kPi);
          wrap(out.yaw);
          out.turning = true;
        }
      }
      wrap(x14);
      if (s != 356 && s != 360) {
        if (x8 >= 0 && x8 < 4) { out.sy = ty[x8]; out.sz = tz[x8]; ++x8; }
      }
      // What the rest of the frame changes.
      if (s == 357 && a == 358) x10 = p->ground_vx;
      if (s == 357 && a == 357) x1C = std::fabs(c->ground_vx);
      else if (s == 357 && a == 362) x1C = std::fabs(c->air_vx);
      else if (s == 358 && a == 362) x1C = std::fabs(c->air_vx);
      else if (s == 361 && (a == 357 || a == 362)) { x1C = std::fabs(c->air_vx); x8 = 0; }
      else if (s == 362 && a == 357) {
        if (std::fabs(x1C) < 0.01f) x1C = 0.01f;
        x14 += K * (xD8 * std::fabs(x1C));
        wrap(x14);
        x8 = 0;
      } else if (s == 362 && a == 362 && p->air_vy < 0.0f && c->air_vy > 0.0f) {   // a bounce
        if (std::fabs(c->stick_x) > x9C) x1C = xBC * std::fabs(c->stick_x);
        x8 = 0;
      }
      if (s == 358 && a != 358) { out.turning = false; out.tip = 0; }
    }
    // A hit slows the roll (the fighter's deal-damage callback).
    if (c->hitlag > 0.0f && !(p->hitlag > 0.0f) && (a == 357 || a == 362)) {
      const float t = c->airborne ? x8C : x7C;
      if (std::fabs(x1C) > t) x1C = std::max(t, x1C - xCC);
      else if (x1C == 0.0f) x1C = t;
    }
  }
  out.on = f.action == 357 || f.action == 358 || f.action == 361 || f.action == 362;
  out.spin = x14;
  return out;
}

float jump_turn(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  const int kind = model.kind();
  const bool yoshi = kind == 14 && f.action == 0x1B;                                   // JumpAerialF
  const bool many = (kind == 4 || kind == 15) && f.action >= 341 && f.action <= 345;   // JumpAerialF1 ... F5
  const bool yoshi_fall = kind == 14 && f.action == 0x20;                              // FallAerial
  if (!yoshi && !many && !yoshi_fall) return 0.0f;
  const int n = model.own_int(0, 0);
  const float back = model.own_value(4, 0.0f);
  if (n <= 0 || n > 120) return 0.0f;
  int32_t start = frame;
  for (int k = 0; k < 600; ++k) {
    const replay::FighterFrame* c = fr.at(port, follower, start);
    if (!c || !same_run(model, fr, port, follower, start, *c)) break;
    --start;
  }
  const replay::FighterFrame* first = fr.at(port, follower, start);
  if (!first) return 0.0f;
  // Yoshi's jump running out: ftYs_JumpAerial_Anim_Cb goes into FallAerial and then still takes its
  // turn's step, on the new state's own variable, which is not 0 there. The fall that follows a
  // jump is one step turned for as long as it lasts (the state logs: every such frame).
  if (yoshi_fall) {
    const replay::FighterFrame* was = fr.at(port, follower, start - 1);
    return was && was->character == f.character && was->action == 0x1B ? -kPi / (float)n : 0.0f;
  }
  // The way it faced as the jump began: the frame before's (the first frame's own has not flipped
  // yet either, unless n is 1 or 2).
  const replay::FighterFrame* before = fr.at(port, follower, start - 1);
  const float facing = before && n <= 2 ? before->facing : first->facing;
  if (!(first->stick_x * facing < -back)) return 0.0f;
  int steps = 0;
  for (int32_t g = start; g <= frame && steps < n; ++g) {
    const replay::FighterFrame* x = fr.at(port, follower, g);
    const replay::FighterFrame* p = fr.at(port, follower, g - 1);
    if (x && g > start && p && x->hitlag > 0.0f && p->hitlag > 0.0f) continue;   // held still
    ++steps;
  }
  return -(float)steps * kPi / (float)n;
}

// The part animations (Fighter x8B0, ftData +0x1C): a slot's joints (a hand, the face, some
// fighters' ears or eyes) take a pose of their own and are kept out of the motion's animation
// (ftAnim_ApplyPartAnim) until the motion changes (Fighter_ChangeMotionState: ftAnim_80070F28).
// They are put on by
//  - the action's script (event 41, ftAction_800727C8: slot, pose, and the frames it comes on
//    over: blinks, mouths, the Ice Climbers' faces);
//  - being hit, for the fighters with slots 3 and 4 (Fox's and Falco's ears, Yoshi's and
//    Ganondorf's eyes: ftXx_Init_OnKnockbackEnter poses them with 3 as a Damage state begins, and
//    OnKnockbackExit with 2 when the hitstun runs out, ftCo_8008F744).
// A timed one comes on over a few frames (FighterModel::pose_part_anim). A motion that carries on
// from another's frame (a special landing or leaving the ground) starts with none, and the script
// events before that frame are not run again. Checked against the state logs' x8B0. (The hand that
// holds an item is hold_item_pose, after this.)
void part_anims(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  if (f.action <= 0x0B) return;
  bool any = false;
  for (int s = 0; s < 5 && !any; ++s) any = model.has_part_anims(s);
  if (!any) return;
  // The frames of this motion: back to where the action began (or began again).
  int32_t start = frame;
  for (int n = 0; n < 3600; ++n) {
    const replay::FighterFrame* c = fr.at(port, follower, start);
    if (!c || !same_run(model, fr, port, follower, start, *c)) break;
    --start;
  }
  struct Put { int pose = -1, before = -1; float time = 0.0f; int32_t at = 0; bool late = false; int32_t shown_at = INT32_MIN; };
  Put slots[5];
  auto put = [&](int slot, int pose, float time, int32_t at) {
    if (slot < 0 || slot > 4) return;
    Put& p = slots[slot];
    p.before = p.pose;
    p.pose = pose;
    p.time = time;
    p.at = at;
    p.late = false;
    p.shown_at = INT32_MIN;
  };
  // The script's, each at the frame the action's count reached it.
  struct Event { float t; int slot, pose, time; };
  std::vector<Event> events;
  float from = -1.0f;
  {
    const replay::FighterFrame* first = fr.at(port, follower, start);
    const replay::FighterFrame* prev = fr.at(port, follower, start - 1);
    if (first && prev && prev->character == first->character && prev->action != first->action && first->action_frame >= 3.0f &&
        first->action_frame - prev->action_frame > 0.5f && first->action_frame - prev->action_frame <= 1.5f)
      from = prev->action_frame;
  }
  walk_script(model.data(), script_of(model, f.action), from, f.action_frame, [&](int op, const uint32_t* w, int, float t) {
    if (op == 41) events.push_back({t, (int)((w[0] >> 19) & 0x7Fu), (int)((w[0] >> 12) & 0x7Fu), (int)(w[0] & 0xFFFu)});
  });
  // Being hit: the Damage states (ftCo_Damage: DamageHi1 ... DamageFlyRoll), from the motion's start;
  // the hitstun out, the first frame its count is at 0.
  const bool hit = f.action >= 0x4B && f.action <= 0x5B && model.has_part_anims(3) && model.has_part_anims(4);
  int32_t out = INT32_MAX;
  if (hit) {
    const replay::FighterFrame* first = fr.at(port, follower, start);
    if (first && first->hitstun > 0.0f)
      for (int32_t g = start; g <= frame; ++g) {
        const replay::FighterFrame* x = fr.at(port, follower, g);
        if (x && x->hitstun <= 0.0f) { out = g; break; }
      }
    put(3, 3, 0.0f, start);
    put(4, 3, 0.0f, start);
    // The hurt pose is put on after the hit's animation step (the knockback's enter callback,
    // ftAnim_ApplyPartAnim on the animation skeleton) and reaches the joints at the next step
    // (ftAnim_800707B0), which hitlag holds back: until then they show the motion's own.
    int32_t g = start + 1;
    for (int n = 0; n < 120; ++n, ++g) {
      const replay::FighterFrame* x = fr.at(port, follower, g);
      if (!x || !anim_frozen(*x, fr.at(port, follower, g - 1))) break;
    }
    slots[3].shown_at = slots[4].shown_at = g;
  }
  size_t e = 0;
  for (int32_t g = start; g <= frame && (e < events.size() || out != INT32_MAX); ++g) {
    const replay::FighterFrame* x = fr.at(port, follower, g);
    if (!x) continue;
    for (; e < events.size() && events[e].t <= x->action_frame + 1e-3f; ++e) {
      put(events[e].slot, events[e].pose, (float)events[e].time, g);
      // An event on the very first frame of an action that begins at frame 0 (no animation step
      // as it begins) is taken after the joints are set: the pose shows from the frame after.
      if (g == start && x->action_frame < 0.5f && events[e].time == 0 && events[e].slot >= 0 && events[e].slot <= 4) slots[events[e].slot].late = true;
    }
    if (g == out) { put(3, 2, 0.0f, g); put(4, 2, 0.0f, g); out = INT32_MAX; }
  }
  bool posed = false;
  for (int s = 0; s < 5; ++s) {
    const Put& p = slots[s];
    if (p.pose < 0 || !model.has_part_anims(s)) continue;
    if (p.late && frame == p.at) continue;
    if (frame < p.shown_at) continue;
    if (p.time > 0.0f && p.before >= 0) posed = model.pose_part_anim(s, p.before) || posed;   // from the pose it had
    posed = model.pose_part_anim(s, p.pose, p.time, frame - p.at + 1) || posed;
  }
  if (posed) model.recompute();
}

// The part poses and the hold of an item, and which joints they hold this frame.
void parts_and_hold(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  auto& pose = model.model().pose();
  const std::vector<HsdModel::Srt> before = pose;
  part_anims(model, fr, port, follower, frame, f);
  if (hold_item_pose(model, fr, port, follower, frame, f)) model.recompute();
  if (model.part_kept_frame != frame) { model.part_before = std::move(model.part_kept); model.part_before_frame = model.part_kept_frame; }
  model.part_kept.clear();
  if (before.size() == pose.size())
    for (size_t j = 0; j < pose.size(); ++j)
      if (std::memcmp(&before[j], &pose[j], sizeof pose[j]) != 0) model.part_kept.emplace_back((int)j, pose[j]);
  model.part_kept_frame = frame;
  // The joints shown this frame are what the next blend step starts from (the hand let go of an
  // item blends back with the motion from the pose).
  if (model.shown_frame == frame && model.shown_pose.size() == pose.size())
    for (const auto& k : model.part_kept) model.shown_pose[(size_t)k.first] = k.second;
}

bool pose_raw(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame) {
  const replay::FighterFrame* f = fr.at(port, follower, frame);
  if (!f) return false;
  model.set_feet(0);
  model_parts(model, fr, port, follower, frame, *f);
  float z = 0.0f;
  star_ko_depth(fr, port, follower, frame, &z);   // a star KO's flight into the background
  model.set_depth(z + f->z);
  const int motion = model.motion_of(f->action);
  const bool bubble = f->character != kYoshiKind;
  if (bubble && (f->action == kGuardOnState || f->action == kGuardReflectState)) {
    // GuardOn (and GuardReflect, which goes on with it): the animation is not played; the joints
    // keep what they had and move toward the guard pose by x0 / x2E8 a frame (ftCo_GuardOn_Anim),
    // from 0 on the frame it went up (ftCo_800921DC).
    int32_t g = frame;
    for (int n = 0; n < 120; ++n) {
      const replay::FighterFrame* p = fr.at(port, follower, g - 1);
      if (!p || (p->action != kGuardOnState && p->action != kGuardReflectState)) break;
      --g;
    }
    // From the pose shown the frame before, its animation played on a frame (Fighter_procAnim runs
    // before the shield goes up).
    const replay::FighterFrame* up_from = fr.at(port, follower, g - 1);
    if (up_from && model.dynamics().any() && model.swung_frame != g - 1 && model.shown_frame == g - 1) {
      model.swung.clear();
      model.swung_frame = g - 1;
      if (model.dynamics_frame == g - 1) model.dynamics().leave_in(model.shown_pose);
      const int swings = model.dynamics_frame == g - 1 ? -1 : model.motion_of(up_from->action);
      for (size_t j = 1; j < model.shown_pose.size(); ++j)
        if (model.dynamics().is_dynamic((int)j, swings)) model.swung.emplace_back((int)j, model.shown_pose[j]);
    }
    if (up_from && pose_raw(model, fr, port, follower, g - 1)) {
      auto keep_swung = [&] {
        if (model.swung_frame != g - 1) return;
        auto& pose = model.model().pose();
        for (const auto& s : model.swung) if ((size_t)s.first < pose.size()) pose[(size_t)s.first] = s.second;
      };
      keep_swung();
      carry_on(model, fr, port, follower, g);
      restore_parts(model, model.model().pose(), g);
      keep_swung();
      // The action before ran out on this very frame: it went to Wait first (ft_8008A2BC from its
      // animation callback), and the shield went up out of Wait's first step, which has moved
      // the joints toward Wait by one frame of its blend.
      const replay::FighterFrame* was = fr.at(port, follower, g - 1);
      const int was_motion = was ? (was->anim >= 0 ? was->anim : model.motion_of(was->action)) : -1;
      const float was_frames = model.motion_frames(was_motion);
      if (was && was->character == f->character && was_frames > 0.0f && !guarding(was->action) && !was->airborne && !(was->hitlag > 1.0f) && !model.motion_loops(was_motion) &&
          was->action != 0x0E && was->action_frame + motion_rate(model, fr, port, follower, g - 1, *was) >= was_frames - 1e-3f) {
        const int kind = held_item_kind(model, fr, port, follower, g - 1);
        int wait = model.motion_of(0x0E);
        if (kind > 0 && kind != 2 && model.motion_frames(6) > 0.0f) wait = 6;
        if (wait >= 0) {
          auto& pose = model.model().pose();
          const std::vector<HsdModel::Srt> before = pose;
          const float B = model.motion_blend(wait);
          if (model.pose_anim(wait, 0.0f) && before.size() == pose.size() && B > 1.0f) {
            std::vector<HsdModel::Srt> from = before;
            const int j = model.motion_handover_joint(was_motion);
            if (j > 0 && (size_t)j < pose.size()) { std::memcpy(from[(size_t)j].rot, pose[(size_t)j].rot, sizeof pose[(size_t)j].rot); std::memcpy(from[(size_t)j].pos, pose[(size_t)j].pos, sizeof pose[(size_t)j].pos); }
            model.blend_from(from, 1.0f / B, wait);
          }
        }
      }
    } else model.pose_action(f->action, 0.0f);
    // The shield comes up from its parent joint (ftCo_800921DC sets its joint's place to 0).
    if (const int sj = model.shield_joint(); sj >= 0) std::memset(model.model().pose()[(size_t)sj].pos, 0, sizeof model.model().pose()[(size_t)sj].pos);
    model_parts(model, fr, port, follower, frame, *f);   // this frame's again, after the one before's
    model.set_turn(0.0f);
    model.set_lean(0.0f);
    model.place(f->x, f->y, f->facing);
    const float n_frames = model.guard_on_frames();
    for (int32_t k = g; k <= frame; ++k) {
      float deg, mag;
      shield_tilt(model, fr, port, follower, k, deg, mag);
      const float w = n_frames > 0 ? std::min(1.0f, (float)(k - g) / n_frames) : 1.0f;
      model.pose_guard(w, mag, deg, motion);
    }
    joint_visibility(model, fr, port, follower, frame);
    parts_and_hold(model, fr, port, follower, frame, *f);   // (kept out of the guard's blend too)
    model.shown_pose = model.model().pose();
    model.shown_frame = frame;
    model.shown_character = f->character;
    return true;
  }
  float hips[3];
  const bool lagged = thrown(f->action) && thrown_hips(model, fr, port, follower, frame, *f, hips);
  motion_target(model, fr, port, follower, frame, *f);
  blend_motions(model, fr, port, follower, frame, *f);
  model.set_turn(jump_turn(model, fr, port, follower, frame, *f) + reflector_turn_step(model, *f));
  const float faces = model_facing(fr, port, follower, frame, *f);
  {
    const EggRoll egg = egg_roll(model, fr, port, follower, frame, *f);
    model.set_squash(egg.sy, egg.sz);
    auto& pose = model.model().pose();
    if (egg.on && pose.size() > 3) {
      pose[3].rot[0] = egg.spin;
      if (egg.turning) { pose[2].rot[2] = egg.tip; model.set_turn(egg.yaw - 0.5f * kPi * (faces < 0.0f ? -1.0f : 1.0f)); }
    }
  }
  model.set_lean(floor_lean(model, *f, faces));
  // Ness thrown by his own PK Thunder (ftNess_atan2): turned along his flight.
  if (f->character == 8 && f->action == 365 && f->air_vx * f->air_vx + f->air_vy * f->air_vy > 1e-6f)
    model.set_lean(f->facing * std::atan2(f->air_vx, f->air_vy) - 0.5f * kPi);
  model.place(f->x, f->y, faces);
  if (thrown(f->action) || carried(f->action)) {
    const int hip = model.common_bone(4);
    if (lagged && hip > 0 && (size_t)hip < model.model().pose().size()) std::memcpy(model.model().pose()[(size_t)hip].pos, hips, sizeof hips);
    hold_thrown(model, fr, port, frame);
  }
  // The entry: flat on the platform while it waits (Entry: ftCommonData +0x6C4's height), then
  // rising to full height over +0x6BC frames (EntryStart: ftCo_EntryStart_Phys).
  if (f->action == 0x142 || f->action == 0x143) {
    const float low = model.common_value(0x6C4, 0.01f);
    float t = 0.0f;
    if (f->action == 0x143) {
      int32_t start = frame;
      for (int n = 0; n < 600; ++n) {
        const replay::FighterFrame* p = fr.at(port, follower, start - 1);
        if (!p || p->action != 0x143) break;
        --start;
      }
      const float total = (float)std::max(1, model.common_int(0x6BC, 30));
      t = std::min(1.0f, (float)(frame - start + 1) / total);
    }
    model.set_height_scale(t * (model.scale() - low) + low);
  } else {
    model.set_height_scale(-1.0f);
  }
  if (bubble && f->action == kGuardState) {   // ftCo_Guard_Anim: the guard pose, tilted
    float deg, mag;
    shield_tilt(model, fr, port, follower, frame, deg, mag);
    model.pose_guard(1.0f, mag, deg, motion);
  }
  // ftFox_SpecialHi_RotateModel: XRotN turned along the flight.
  if (fox_like(f->character) && (f->action == kFxHi || f->action == kFxAirHi))
    model.turn_part_x(kXRotN, 2.0f * kPi - flight_angle(fr, port, follower, frame));
  // Pikachu's and Pichu's Quick Attack (ftpikachuspecialhi.c): while it darts, XRotN is turned
  // along its flight and stretched (ftPk_SpecialHi_8012642C in the air: the atan2 of its own
  // speed, x over y, by the way it faces, plus own attribute x78 less a quarter turn, scaled by
  // x7C; on the ground x68 over the floor's angle and x6C: a level floor here).
  if ((f->character == 12 || f->character == 23) && (f->action == 354 || f->action == 357)) {
    const bool air = f->action == 357;
    const int xrot = model.common_bone(kXRotN);
    auto& pose = model.model().pose();
    if (xrot > 0 && (size_t)xrot < pose.size()) {
      const float angle = air ? f->facing * std::atan2(f->air_vx, f->air_vy) + (model.own_value(0x78, 0.0f) - 0.5f * kPi) : model.own_value(0x68, 0.0f);
      model.turn_part_x(kXRotN, angle);
      const uint32_t at = air ? 0x7Cu : 0x6Cu;
      for (uint32_t k = 0; k < 3; ++k) {
        const float v = model.own_value(at + 4u * k, 1.0f);
        if (v > 0.01f && v < 100.0f) model.model().pose()[(size_t)xrot].scale[k] = v;
      }
      model.recompute();
    }
  }
  // DamageFlyRoll (ftCo_DamageFlyRoll_Phys): XRotN turned along the flight, its own speed and the
  // knockback's together, from straight up (the lbVector atan2 of x over y), by the way it faces.
  if (f->action == 0x5B) {
    const float vx = f->air_vx + f->kb_vx, vy = f->air_vy + f->kb_vy;
    model.turn_part_x(kXRotN, f->facing * std::atan2(vx, vy));
  }
  // The joints the animations have shown and hidden.
  joint_visibility(model, fr, port, follower, frame);
  // The part animations (the face, the ears), then the hand that holds an item: over the motion,
  // its blend and the guard's pose.
  parts_and_hold(model, fr, port, follower, frame, *f);
  return true;
}

void blend_motions(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  const int motion = model.motion_of(f.action);
  auto& pose = model.model().pose();
  if (motion < 0) {   // no animation: the joints as they were
    model.shown_pose = pose;
    model.shown_frame = frame;
    model.shown_character = f.character;
    return;
  }
  auto step = [&](int32_t g, const std::vector<HsdModel::Srt>& shown_before) {
    float t[3];
    int n = 0;
    if (!blend_weights(model, fr, port, follower, g, t, n)) { pose = shown_before; return; }
    const std::vector<HsdModel::Srt>* before = &shown_before;
    std::vector<HsdModel::Srt> carried, handed;
    const replay::FighterFrame* c = fr.at(port, follower, g);
    if (t[0] < 1.0f && c && !same_run(model, fr, port, follower, g, *c) && shown_before.size() == pose.size()) {
      const std::vector<HsdModel::Srt> target = pose;
      pose = shown_before;
      carry_on(model, fr, port, follower, g);
      carried = pose;
      pose = target;
      before = &carried;
    }
    // A new motion takes the joint the one before hands over (a Turn's YRotN) from its own
    // animation at once: its turn and place are not blended in (Fighter_ChangeMotionState).
    if (c && !same_run(model, fr, port, follower, g, *c) && before->size() == pose.size()) {
      const replay::FighterFrame* was = fr.at(port, follower, g - 1);
      const int j = was && was->character == c->character ? model.motion_handover_joint(was->anim >= 0 ? was->anim : model.motion_of(was->action)) : -1;
      if (j > 0) {
        handed = *before;
        std::memcpy(handed[(size_t)j].rot, pose[(size_t)j].rot, sizeof pose[(size_t)j].rot);
        std::memcpy(handed[(size_t)j].pos, pose[(size_t)j].pos, sizeof pose[(size_t)j].pos);
        before = &handed;
      }
    }
    // The joints a part pose held the frame before start from where it had them.
    std::vector<HsdModel::Srt> parted;
    if (c && !same_run(model, fr, port, follower, g, *c) && before->size() == pose.size() && (model.part_kept_frame == g - 1 || model.part_before_frame == g - 1)) {
      parted = *before;
      restore_parts(model, parted, g);
      before = &parted;
    }
    // Each ftAnim_8006E9B4 moves the joints from where the last one left them toward the motion.
    if (n == 1) {
      model.blend_from(*before, t[0], motion);
    } else {
      const std::vector<HsdModel::Srt> anim = pose;
      std::vector<HsdModel::Srt> shown = *before;
      // Each step plays the animation on by its rate: the earlier ones blend toward its earlier
      // frames (a walk's first steps at a rate of 1, as in blend_weights).
      const float r = (c->action >= 0x0F && c->action <= 0x11) ? 1.0f : anim_rate(model, fr, port, follower, g, *c);
      for (int i = 0; i < n; ++i) {
        const float back = (float)(n - 1 - i) * r;
        if (back > 0.0f && c->action_frame - back >= 0.0f) {
          replay::FighterFrame q = *c;
          q.action_frame = c->action_frame - back;
          motion_target(model, fr, port, follower, g, q);
        } else {
          pose = anim;
        }
        model.blend_from(shown, t[i], motion);
        shown = pose;
      }
    }
  };
  if (model.shown_frame == frame - 1 && model.shown_character == f.character && model.shown_pose.size() == pose.size()) {
    // (Posed again since its joints swung, for an effect of its: they are where they swung to.)
    if (model.dynamics_frame == frame - 1) model.dynamics().leave_in(model.shown_pose);
    model.step_from = model.shown_pose;
    model.step_from_frame = frame - 1;
    const std::vector<HsdModel::Srt> before = model.step_from;
    step(frame, before);
  } else if (model.shown_frame == frame && model.step_from_frame == frame - 1 && model.shown_character == f.character && model.step_from.size() == pose.size()) {
    // The same frame posed again: from the same pose (with the part poses and the hand it held).
    const std::vector<HsdModel::Srt> before = model.step_from;
    step(frame, before);
  } else {
    // Back to where the shown pose was the animation's own: a frame not blending.
    const std::vector<HsdModel::Srt> target = pose;
    int32_t k0 = frame;
    for (int guard = 0; guard < 16; ++guard) {
      const replay::FighterFrame* c = fr.at(port, follower, k0);
      if (!c) break;
      float t[3];
      int n = 0;
      if (blend_weights(model, fr, port, follower, k0, t, n) && n > 0 && t[n - 1] >= 1.0f) break;
      if (frame - k0 >= kBlendLook) break;
      int32_t s = k0;   // back before this motion's start
      while (frame - s < kBlendLook) {
        const replay::FighterFrame* x = fr.at(port, follower, s);
        if (!x || !same_run(model, fr, port, follower, s, *x)) break;
        --s;
      }
      if (!fr.at(port, follower, s - 1)) { k0 = s; break; }
      k0 = s - 1;
    }
    if (k0 < frame) {
      const replay::FighterFrame* c = fr.at(port, follower, k0);
      std::vector<HsdModel::Srt> shown;
      if (c && model.motion_of(c->action) >= 0) {
        motion_target(model, fr, port, follower, k0, *c);
        auto lean = model.lean_state();
        motion_post(model, fr, port, follower, k0, *c);
        model.set_lean_state(std::move(lean));
        shown = pose;
      } else if (c) {   // no animation there: the joints as they were (pose_motion finds them)
        motion_target(model, fr, port, follower, k0, *c);
        shown = pose;
      }
      for (int32_t g = k0 + 1; g <= frame; ++g) {
        const replay::FighterFrame* x = fr.at(port, follower, g);
        if (!x) continue;
        if (g == frame) break;   // the last step below, on the target
        motion_target(model, fr, port, follower, g, *x);
        if (model.motion_of(x->action) < 0) { shown = pose; continue; }
        if (shown.size() == pose.size()) {
          const std::vector<HsdModel::Srt> before = shown;
          step(g, before);
        }
        auto lean = model.lean_state();
        motion_post(model, fr, port, follower, g, *x);
        model.set_lean_state(std::move(lean));
        shown = pose;
      }
      pose = target;
      if (shown.size() == pose.size()) step(frame, shown);
    }
  }
  motion_post(model, fr, port, follower, frame, f);
  model.shown_pose = pose;
  model.shown_frame = frame;
  model.shown_character = f.character;
}

}  // namespace

void fighter_depths(replay::Frames& fr, const FighterLookup& fighter, DepthWalk* walk, int32_t last) {
  if (!walk) for (auto& port : fr.fighters) for (auto& v : port) for (replay::FighterFrame& f : v) f.z = 0.0f;
  if (!fighter) return;
  auto capture = [](int a) { return a >= 0xDF && a <= 0xE4; };   // CapturePulledHi ... CaptureDamageLw
  // Fighter x2219_b1 (no push at all): coming in, on the respawn platform. x221D_b5 (not pushed by
  // the others): rolls and the spot dodge, climbing up from a ledge. (The state logs' flags.)
  auto no_push = [](int a) { return a <= 0x0D || (a >= 0x142 && a <= 0x144); };
  auto not_pushed = [](int a) { return (a >= 0xE9 && a <= 0xEB) || (a >= 0xFE && a <= 0x107); };
  // The others a fighter is not pushed by: one holding or held (Fighter victim_gobj).
  auto holding = [&](int a, int my_action) {
    return a == 0xD5 || (a >= 0xD7 && a <= 0xD9) || (a >= 0xDF && a <= 0xE8) || thrown(a) || (a >= 0xDB && a <= 0xDE && thrown(my_action));
  };
  struct Box { bool ok = false; float x = 0, half = 0; };
  std::map<int, Box> boxes;   // by internal kind
  auto box_of = [&](int port, int follower, int kind) -> const Box& {
    auto it = boxes.find(kind);
    if (it != boxes.end()) return it->second;
    Box b;
    if (FighterModel* m = fighter(port, follower, kind)) {
      const Archive& d = m->data();
      uint32_t ft = 0, p = 0, w = 0;
      if (d.root_at(0, &ft) && d.pointer(ft + 0x50, &p) && d.u32(p, &w)) {
        b.x = f32_of(w);
        if (d.u32(p + 4, &w)) { b.half = f32_of(w); b.ok = true; }
      }
    }
    return boxes[kind] = b;
  };
  // The push a frame and the furthest it goes: a fighter's (ftCommonData x454, x458), and a second
  // fighter's (the Ice Climbers' Nana: x45C, x460).
  float step = 0.1f, most = 1.4f, sub_step = 0.1f, sub_most = 3.8f;
  for (int p = 0; p < 4; ++p) {
    const replay::FighterFrame* any = nullptr;
    for (const replay::FighterFrame& f : fr.fighters[p][0]) if (f.have) { any = &f; break; }
    if (!any) continue;
    if (FighterModel* m = fighter(p, 0, any->character)) {
      step = m->common_value(0x454, step); most = m->common_value(0x458, most);
      sub_step = m->common_value(0x45C, sub_step); sub_most = m->common_value(0x460, sub_most);
      break;
    }
  }
  if (!(step > 0.0f && step < 10.0f) || !(most > 0.0f && most < 100.0f)) { step = 0.1f; most = 1.4f; }
  if (!(sub_step > 0.0f && sub_step < 10.0f) || !(sub_most > 0.0f && sub_most < 100.0f)) { sub_step = 0.1f; sub_most = 3.8f; }
  // Whether fighter `a` (last frame) stands in `o`: on the ground on the same floor line or the
  // next, their boxes overlapping. d: how far apart, signed.
  auto overlap = [&](int p, int e, const replay::FighterFrame& a, int q, const replay::FighterFrame& o, float& d) {
    if (std::fabs(o.y - a.y) > 1.0f) return false;   // (the same floor line, or the next)
    const Box& mine = box_of(p, e, a.character);
    const Box& theirs = box_of(q, 0, o.character);
    if (!mine.ok || !theirs.ok) return false;
    d = (mine.x * a.facing + a.x) - (o.facing * theirs.x + o.x);
    return std::fabs(d) < mine.half + theirs.half;
  };
  DepthWalk whole;
  auto& z = (walk ? walk : &whole)->z;
  if (!walk) last = fr.last;
  for (int32_t f = std::max(fr.first + 1, walk ? walk->next : INT32_MIN); f <= last; ++f) {
    float next[4][2] = {};
    const bool next_ok[4] = {fr.at(0, 0, f) != nullptr, fr.at(1, 0, f) != nullptr, fr.at(2, 0, f) != nullptr, fr.at(3, 0, f) != nullptr};
    for (int p = 0; p < 4; ++p) for (int e = 0; e < 2; ++e) {
      const replay::FighterFrame* cur = fr.at(p, e, f);
      const replay::FighterFrame* prev = fr.at(p, e, f - 1);
      if (!cur || !prev) continue;
      const int a = cur->action, pa = prev->action;
      // The Climbers' special together (ftnanaspecials.c): Nana is put where Popo is.
      if (e && a >= 341 && next_ok[p]) {
        const replay::FighterFrame* lead = fr.at(p, 0, f);
        if (lead && lead->action >= 341 && lead->x == cur->x && lead->y == cur->y) { next[p][e] = next[p][0]; continue; }
      }
      // Off the ground by a move that takes every jump (ftCommon_8007D60C: an up special, some side ones): as deep as it
      // was, until something else puts it in the air (ftCommon_8007D5D4: back at 0).
      if (cur->airborne && (a >= 341 || (a >= 0x23 && a <= 0x25)) && cur->jumps == 0 && (prev->airborne ? z[p][e] != 0.0f : a >= 341)) { next[p][e] = z[p][e]; continue; }
      if (a <= 0x0B || thrown(a) || (cur->airborne && !capture(a))) continue;   // back at 0
      // Landing straight out of a ground action (a jump's squat into an air dodge that lands the same
      // frame): it was in the air in between, so it is back at 0.
      if (((a >= 0x2A && a <= 0x2B) || (a >= 0x46 && a <= 0x4A)) && pa != a && !prev->airborne && !((pa >= 0x2A && pa <= 0x2B) || (pa >= 0x46 && pa <= 0x4A))) continue;
      if (prev->hitlag > 0.0f && cur->hitlag > 0.0f) { next[p][e] = z[p][e]; continue; }   // held still
      const float mine_step = e ? sub_step : step, mine_most = e ? sub_most : most;
      const float zn = z[p][e];
      float push = 0.0f;
      if (!no_push(pa) && !prev->airborne) {
        if (!not_pushed(pa)) {
          // A second fighter standing in its leader goes behind it (ftCommon_8007DFD0).
          if (e) {
            const replay::FighterFrame* lead = fr.at(p, 0, f - 1);
            float d = 0.0f;
            if (lead && lead->action > 0x0B && !lead->airborne && overlap(p, e, *prev, p, *lead, d)) push -= sub_step;
          }
          // The other players' fighters (ftCommon_8007DD7C: not their second fighters, not one holding another).
          for (int q = 0; q < 4; ++q) {
            if (q == p) continue;
            const replay::FighterFrame* o = fr.at(q, 0, f - 1);
            if (!o || o->action <= 0x0B || o->airborne || holding(o->action, pa)) continue;
            float d = 0.0f;
            if (!overlap(p, e, *prev, q, *o, d)) continue;
            const float dz = zn - z[q][0];
            if (dz != 0.0f) push += dz < 0.0f ? -step : step;
            else if (d != 0.0f) push += d < 0.0f ? -step : step;
            else push += q < p ? -step : step;
          }
        }
        if (push == 0.0f && zn != 0.0f) push = zn < 0.0f ? mine_step : -mine_step;
        if ((push > 0.0f && zn < 0.0f && zn + push >= 0.0f) || (push < 0.0f && zn > 0.0f && zn + push <= 0.0f)) push = -zn;
        if (zn + push > mine_most) push = mine_most - zn;
        else if (zn + push < -mine_most) push = -mine_most - zn;
      }
      float base = zn;
      if (capture(a) && (capture(pa) || a == 0xDF)) {
        bool found = false;
        for (int q = 0; q < 4 && !found; ++q) for (int qe = 0; qe < 2 && !found; ++qe) {
          const replay::FighterFrame* g = (q != p || qe != e) ? fr.at(q, qe, f) : nullptr;
          if (!g || q == p || g->action < 0xD4 || g->action > 0xDA) continue;   // Catch ... CatchCut
          FighterModel* gm = fighter(q, qe, g->character);
          const int hand = gm ? gm->common_bone(0x34) : 0;
          // Link, Young Link and Samus pull with the hookshot's or the grapple beam's tip, not the
          // hand (ftCo_CatchPull: the item's joint). The item is not modelled here: the tip is
          // taken to be as deep as its owner, which is within a unit of the game's.
          const bool tether = (g->character == 6 || g->character == 20 || g->character == 13) && (a == 223 || a == 226);   // (while it is pulled in)
          if (tether) base = z[q][qe];
          else if (hand > 0 && (size_t)hand < gm->model().joints().size()) {
            // (A match being played: the preview goes on from what it showed last, which this must not disturb.)
            const std::vector<HsdModel::Srt> shown = gm->shown_pose, step_from = gm->step_from;
            const auto visibility = gm->visibility;
            const int32_t shown_frame = gm->shown_frame, step_from_frame = gm->step_from_frame, visibility_frame = gm->visibility_frame;
            const int shown_character = gm->shown_character;
            if (pose_raw(*gm, fr, q, qe, f)) base = gm->model().joints()[(size_t)hand].world.m[2][3] + z[q][qe];
            gm->shown_pose = shown; gm->step_from = step_from; gm->visibility = visibility;
            gm->shown_frame = shown_frame; gm->step_from_frame = step_from_frame; gm->visibility_frame = visibility_frame;
            gm->shown_character = shown_character;
          }
          found = true;
        }
      }
      next[p][e] = base + push;
      // Held at the end of a floor it would run off (the ground collision puts it back on the
      // floor's end, depth and all): its own ground speed still points past the end it stands on.
      const float run = std::fabs(cur->ground_vx) > 1e-4f ? cur->ground_vx : prev->ground_vx;   // (stopped there this frame: the speed it came with)
      if (!cur->airborne && !prev->airborne && std::fabs(run) > 1e-4f && !capture(a)) {
        for (const StageFloor& l : stage_floors()) {
          const bool left = l.x0 <= l.x1;
          const float lx = left ? l.x0 : l.x1, ly = left ? l.y0 : l.y1, rx = left ? l.x1 : l.x0, ry = left ? l.y1 : l.y0;
          const int lnext = left ? l.before : l.after, rnext = left ? l.after : l.before;
          const bool at_left = run < 0.0f && lnext < 0 && std::fabs(cur->x - lx) < 0.01f && std::fabs(cur->y - ly) < 0.5f;
          const bool at_right = run > 0.0f && rnext < 0 && std::fabs(cur->x - rx) < 0.01f && std::fabs(cur->y - ry) < 0.5f;
          if (at_left || at_right) { next[p][e] = 0.0f; break; }
        }
      }
    }
    for (int p = 0; p < 4; ++p) for (int e = 0; e < 2; ++e) {
      z[p][e] = next[p][e];
      auto& v = fr.fighters[p][e];
      if ((size_t)(f - fr.first) < v.size() && v[(size_t)(f - fr.first)].have) v[(size_t)(f - fr.first)].z = z[p][e];
    }
  }
  if (walk) return;
  // (The models were posed along the way: whoever poses them next starts afresh.)
  for (int p = 0; p < 4; ++p) for (int e = 0; e < 2; ++e)
    for (const replay::FighterFrame& f : fr.fighters[p][e]) {
      if (!f.have) continue;
      if (FighterModel* m = fighter(p, e, f.character)) { m->shown_frame = INT32_MIN; m->dynamics_frame = INT32_MIN; m->visibility_frame = INT32_MIN; }
    }
}

namespace {
// One frame of the dynamics (Fighter_procDynamics), the fighter posed for it.
void step_dynamics(FighterModel& model, const replay::FighterFrame& f, int32_t frame) {
  // ftCo_8009DD94: the floor is checked when the fighter stands on the ground (x34_scale.y, a mushroom's size, not its body's).
  // Mewtwo's holds and throws (0xDF-0xE8) count as on the ground wherever it is (ftdynamics.c).
  const bool ground = (!f.airborne || (model.kind() == 16 && f.action >= 0xDF && f.action <= 0xE8));
  // The lines it stands on, joined end to end; a level piece at its feet on a platform that moves (Randall, Fountain of
  // Dreams' and the like), whose lines the file has around its own joint.
  static thread_local std::vector<StageFloor> floors;
  floors.clear();
  if (ground) {
    const std::vector<StageFloor>& all = stage_floors();
    const int on = floor_under(f);
    if (on < 0) {
      StageFloor flat;
      flat.x0 = f.x - 10.0f; flat.x1 = f.x + 10.0f; flat.y0 = flat.y1 = f.y;
      floors.push_back(flat);
    } else {
      floors.push_back(all[(size_t)on]);
      for (int way = 0; way < 2; ++way)
        for (int n = 0, i = on; n < 8; ++n) {
          i = way ? all[(size_t)i].after : all[(size_t)i].before;
          if (i < 0 || (size_t)i >= all.size() || i == on) break;
          floors.push_back(all[(size_t)i]);
        }
    }
  }
  static thread_local Wind wind;
  wind.at_frame(match_gusts(), frame);
  model.dynamics().step(model.model(), model.motion_of(f.action), ground, floors, wind, [&] { model.recompute(); });
  model.step_worn(ground, floors, wind);
}
}  // namespace

// The shake a fighter is drawn with after a hit (ftCo_80090594 on the hit, the step in
// Fighter_procAnim, ftCommon_8008021C at the frame's end, drawn by ftDrawCommon_8008051C). A hit
// that deals damage sets x18fa to ftCommonData +0x168 times the hit's hitlag plus +0x16C frames
// (the replay's hitlag on the frame of the hit), and the table by where the fighter is: in the air
// table 0, on the ground table 1 along the floor (its normal (nx, ny) at the hit: x times ny, y less
// x times nx), electric hits table 2. Each frame after, it steps one entry on, wrapping round the
// table; x by the way the fighter faces. Checked against a Dolphin FIFO recording: a pummel with
// hitlag 3 shakes Fox -3, -1.5 and 3 in x on its three frames.
// Where it was is as the hit found it, before it was sent flying; a hit's element is the hitbox's (set_match). Hits that
// put to sleep, disable or turn (the Cape) don't shake. (The grab-mash shake, x2224_b5, and ftCo_800DEEE8's are not done.)
void damage_shake(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  model.set_shake(0.0f, 0.0f);
  if (f.hitlag < 0.0f) return;
  const float per_hitlag = model.common_value(0x168, 1.3f), plus = model.common_value(0x16C, 0.0f);
  for (int32_t h = frame; h > frame - 64; --h) {
    const replay::FighterFrame* x = fr.at(port, follower, h);
    const replay::FighterFrame* b = fr.at(port, follower, h - 1);
    if (!x || !b || x->character != f.character) return;
    // The hit: damage taken, into hitlag.
    if (x->percent > b->percent + 0.001f && x->hitlag > 0.0f && x->action >= 0x0E) {
      const int frames = (int)(uint16_t)(per_hitlag * x->hitlag + plus);
      const int k = frame - h;
      if (k >= frames) return;
      const auto made_of = match_shared().hit_element.find(hit_key(h, port, follower));
      const int element = made_of == match_shared().hit_element.end() ? 0 : made_of->second;
      if (element == 6 || element == 7 || element == 10 || element == 12) return;
      const int table = element == 2 ? 2 : b->airborne ? 0 : 1;
      float sh[2];
      if (!model.damage_shift(table, k, sh)) return;
      const float sx = sh[0] * f.facing;
      if (table != 1) { model.set_shake(sx, sh[1]); return; }
      float nx = 0.0f, ny = 1.0f;   // the floor's normal under it at the hit
      const std::vector<StageFloor>& floors = stage_floors();
      float best = 0.75f;
      for (const StageFloor& l : floors) {
        const float lo = std::min(l.x0, l.x1), hi = std::max(l.x0, l.x1);
        if (x->x < lo - 0.01f || x->x > hi + 0.01f || hi - lo < 1e-4f) continue;
        const float y = l.y0 + (l.y1 - l.y0) * (x->x - l.x0) / (l.x1 - l.x0);
        if (std::fabs(y - x->y) < best) {
          best = std::fabs(y - x->y);
          float dx = l.x1 - l.x0, dy = l.y1 - l.y0;
          if (dx < 0.0f) { dx = -dx; dy = -dy; }
          const float len = std::sqrt(dx * dx + dy * dy);
          nx = -dy / len; ny = dx / len;
        }
      }
      model.set_shake(ny * sx, -nx * sx + sh[1]);
      return;
    }
  }
}

// The costume's animated textures (eyes, faces) at `frame`. The script's event 40 (ftAction_800726F4:
// a texture of the list, a second when its flag is set, and the frame they show) sets them; a new
// motion puts them all back to 0 (Fighter_ChangeMotionState: ftAnim_80070654) unless it passes
// Ft_MF_SkipMatAnim, which the moves that go on in another form do (an air or ground switch, a
// bury, a bounce: the action's count carries on). So: each texture as the last event of the
// action's run left it, else as the run before left it when this one carries its count on, else 0.
// (Checked against a Dolphin FIFO recording: Marth's eyes close on Turn's first two frames.)
// A hit puts the hurt face on (ftCommon_8007F824, ft<Xx>_Init_OnKnockbackEnter: textures 0 and 1, Mewtwo's
// 0 and 2, at frame 3) as its Damage state begins, and frame 0 when the hitstun runs out (ftCo_8008F744).
void costume_textures(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, const replay::FighterFrame& f) {
  const size_t n = model.texture_anim_count();
  if (!n) return;
  std::vector<float> out(n, 0.0f);
  std::vector<bool> done(n, false);
  int32_t g = frame;
  replay::FighterFrame c = f;
  for (int depth = 0; depth < 8; ++depth) {
    int32_t s = g;
    for (int k = 0; k < 600; ++k) {
      const replay::FighterFrame* x = fr.at(port, follower, s);
      if (!x || !same_run(model, fr, port, follower, s, *x)) break;
      --s;
    }
    std::vector<float> run(n, -1.0f);
    const replay::FighterFrame* first = fr.at(port, follower, s);
    auto face = [&](float v) { for (size_t i : {(size_t)0, (size_t)(model.kind() == 16 ? 2 : 1)}) if (i < n) run[i] = v; };
    const bool faceless = model.kind() == 2 || model.kind() == 13 || model.kind() == 24 || model.kind() == 25;   // ftData_OnKnockbackEnter has none
    const bool hurt = first && !faceless && ((c.action >= 0x4B && c.action <= 0x5B) || c.action == 0x145);
    float well = -1.0f;   // the action's count as the hitstun ran out
    if (hurt) {
      face(3.0f);
      if (c.action != 0x145 && first->hitstun > 0.0f)
        for (int32_t h = s; h <= g; ++h) {
          const replay::FighterFrame* x = fr.at(port, follower, h);
          if (x && x->hitstun <= 0.0f) { well = x->action_frame; break; }
        }
    }
    bool still = well >= 0.0f;
    walk_script(model.data(), script_of(model, c.action), -1.0f, c.action_frame, [&](int op, const uint32_t* w, int, float t) {
      if (op != 40 || (hurt && t < 0.5f)) return;
      if (still && t > well) { face(0.0f); still = false; }
      const int idx = (int)((w[0] >> 18) & 0x7Fu), idx2 = (int)((w[0] >> 11) & 0x7Fu);
      int fv = (int)(w[0] & 0x7FFu);
      if (fv & 0x400) fv -= 0x800;
      if (idx >= 0 && (size_t)idx < n) run[(size_t)idx] = (float)fv;
      if ((w[0] >> 25) & 1u) if (idx2 >= 0 && (size_t)idx2 < n) run[(size_t)idx2] = (float)fv;
    });
    if (still) face(0.0f);
    for (size_t i = 0; i < n; ++i) if (!done[i] && run[i] >= 0.0f) { out[i] = run[i]; done[i] = true; }
    const replay::FighterFrame* prev = fr.at(port, follower, s - 1);
    if (!first || !prev || prev->character != first->character || first->action_frame <= 1.5f) break;
    g = s - 1;
    c = *prev;
  }
  model.set_texture_frames(out);
}

bool pose_replay_fighter(FighterModel& model, const replay::Frames& fr, int port, int follower, int32_t frame, bool dynamics) {
  if (!pose_base(model, fr, port, follower, frame)) return false;
  if (const replay::FighterFrame* f = fr.at(port, follower, frame)) {
    damage_shake(model, fr, port, follower, frame, *f);
    costume_textures(model, fr, port, follower, frame, *f);
  }
  if (!dynamics || !model.dynamics().any()) return true;
  constexpr int32_t kWarm = 90;   // frames run before a jump: the chains settle well within it
  int32_t& at = model.dynamics_frame;
  if (at == frame) {   // drawn again: as the last step left it
    model.dynamics().put_back(model.model());
    if (model.shown_frame == frame) model.dynamics().leave_in(model.shown_pose);
    model.recompute();
    return true;
  }
  int32_t from = at + 1;
  if (at == INT32_MIN || frame <= at || frame - at > 10) {
    from = std::max(fr.first, frame - kWarm);
    pose_base(model, fr, port, follower, from);
    model.dynamics().reset(model.model());
    model.reset_worn();
  }
  bool posed = false;
  const int32_t warm = from != at + 1 ? from : INT32_MIN;   // the first frame after a reset steps
  for (int32_t k = from; k <= frame; ++k) {
    const replay::FighterFrame* f = fr.at(port, follower, k);
    if (!f || !pose_base(model, fr, port, follower, k)) continue;
    // Held in hitlag (x2219_b5; the frame of the hit too): Fighter_procDynamics doesn't run.
    const bool stepped = !(f->hitlag > 0.0f && k != warm);
    posed = true;
    if (stepped) {
      step_dynamics(model, *f, k);
    } else {
      static thread_local Wind wind;
      wind.at_frame(match_gusts(), k);
      model.dynamics().hold(model.model(), model.motion_of(f->action), wind, [&] { model.recompute(); });
    }
    at = k;
    if (model.shown_frame == k) model.dynamics().leave_in(model.shown_pose);
  }
  if (!posed) {
    model.dynamics().put_back(model.model());
    model.recompute();
  }
  at = frame;
  return true;
}

// ---------------------------------------------------------------- the match

void EffectWorld::set_hits(std::vector<HitEvent> hits) {
  hits_ = std::move(hits);
  std::stable_sort(hits_.begin(), hits_.end(), [](const HitEvent& a, const HitEvent& b) { return a.frame < b.frame; });
  frame_ = INT32_MIN;
}

void EffectWorld::set_match(Canvas& canvas, const replay::Frames* frames, FighterLookup fighter, std::vector<HitEvent> hits) {
  live_match_ = catching_up_ = false;
  set_hits(std::move(hits));
  frames_ = frames;
  lookup_ = std::move(fighter);
  tracks_.clear();
  items_.clear();
  item_attr0_.clear();
  publish_match();
  if (!frames_ || !lookup_) return;
  // Who is in the match, and the item kinds it has.
  std::vector<LiveFighter> roster;
  for (int port = 0; port < 4; ++port)
    for (int follower = 0; follower < 2; ++follower) {
      std::vector<int> kinds;
      for (const replay::FighterFrame& f : frames_->fighters[port][follower])
        if (f.have && std::find(kinds.begin(), kinds.end(), f.character) == kinds.end()) kinds.push_back(f.character);
      for (int kind : kinds) roster.push_back({port, follower, kind});
    }
  std::vector<bool> kinds(0x100, false);
  for (const auto& f : frames_->items)
    for (const replay::ItemFrame& it : f)
      if (it.kind < kinds.size()) kinds[it.kind] = true;
  load_match(canvas, roster, kinds);
  publish_match();
  index_items_in_hand(*frames_, frames_->first, frames_->last);
  for (Track& t : tracks_) charge_frames(t, frames_->last);
  // What a projectile hits with is in its own script.
  for (HitEvent& h : hits_)
    if (h.item >= 0) item_hit(h.item, h.item_state, &h.element, &h.severity, &h.sound);
  for (const HitEvent& h : hits_)
    if (!h.clank) match_shared().hit_element[hit_key(h.frame, h.port, h.follower)] = h.element;
}

void EffectWorld::publish_match() {
  use();
  match_shared().models = lookup_;
  for (const auto& a : item_attr0_) match_shared().item_attr0[a.first] = a.second;
  match_shared().hit_element.clear();
  match_gusts().clear();
}

// ---- a match still being played

void EffectWorld::set_live_match(Canvas& canvas, const replay::Frames* frames, FighterLookup fighter, const std::vector<LiveFighter>& roster, bool items_on) {
  live_match_ = true;
  catching_up_ = true;
  live_begun_ = false;
  live_followed_ = stage_warm_ = INT32_MIN;
  live_depths_ = DepthWalk();
  live_walk_ = QuakeWalk();
  live_quakes_.clear();
  set_hits({});
  frames_ = frames;
  lookup_ = std::move(fighter);
  tracks_.clear();
  items_.clear();
  item_attr0_.clear();
  if (!frames_ || !lookup_) return;
  std::vector<bool> kinds(0x100, false);
  auto all = [&](int from, int to) { for (int k = from; k <= to; ++k) kinds[(size_t)k] = true; };
  all(0x30, 0xA0);   // the fighters' (those in the match alone are loaded)
  all(0xD0, 0xFF);   // the stage's
  if (items_on) { all(0x00, 0x2F); all(0xA1, 0xCF); }
  for (const LiveFighter& f : roster)
    if (f.kind == kPeach) for (const CommonItem& c : kCommonItems) kinds[(size_t)c.kind] = true;   // her pulls
  load_match(canvas, roster, kinds);
}

constexpr int32_t kLiveBack = 300;   // frames back a hit or a shake may still be seen from
void EffectWorld::follow_live(replay::Frames& frames, int32_t last) {
  use();
  if (!live_match_ || !loaded() || !frames_ || !lookup_) return;
  if (!live_begun_) { publish_match(); live_begun_ = true; }
  const int32_t from = live_followed_ == INT32_MIN ? frames.first : live_followed_ + 1;
  if (last < from) return;
  live_followed_ = last;
  index_items_in_hand(frames, from, last);
  for (Track& t : tracks_) charge_frames(t, last);
  fighter_depths(frames, lookup_, &live_depths_, last);
  live_depths_.next = last + 1;
  // Joined late: the hits and shakes that can still be seen.
  const int32_t seen = std::max(from, last - kLiveBack);
  const size_t before = hits_.size();
  find_hits(frames, lookup_, seen, last, hits_);
  for (size_t i = before; i < hits_.size(); ++i) {
    HitEvent& h = hits_[i];
    if (h.item >= 0) item_hit(h.item, h.item_state, &h.element, &h.severity, &h.sound);
    if (!h.clank) match_shared().hit_element[hit_key(h.frame, h.port, h.follower)] = h.element;
  }
  quakes(seen, last, live_walk_, live_quakes_);
  while (!live_quakes_.empty() && live_quakes_.front().first < last - kLiveBack) live_quakes_.erase(live_quakes_.begin());
  auto& gusts = match_gusts();
  gusts.erase(std::remove_if(gusts.begin(), gusts.end(), [&](const Gust& g) { return g.life >= 0 && g.from + g.life < last - kLiveBack; }), gusts.end());
}

void EffectWorld::load_match(Canvas& canvas, const std::vector<LiveFighter>& roster, const std::vector<bool>& kinds) {
  for (const LiveFighter& f : roster) {
    if (!tracks_.empty() && tracks_.back().port == f.port && tracks_.back().follower == f.follower) continue;
    Track t;
    t.port = f.port;
    t.follower = f.follower;
    tracks_.push_back(t);
  }
  // The items Fox's and Falco's specials make (ftData +0x48: the laser, the blaster, the Illusion),
  // from the model of whoever plays them.
  for (const LiveFighter& who : roster) {
    {
      struct { int character; } f{who.kind};
      if (!(fox_like(f.character) || f.character == kPeach) || items_.count(f.character)) continue;
      FighterModel* fm = lookup_(who.port, who.follower, f.character);
      if (!fm) continue;
      const Archive& d = fm->data();
      uint32_t base = fm->data_base();
      if (!base) base = canvas.upload_raw(d.bytes(0, d.size()), d.size());
      if (!base) continue;
      CharItems ci;
      uint32_t ft = 0, list = 0;
      if (!d.root_at(0, &ft) || !d.pointer(ft + 0x48, &list)) continue;
      auto article = [&](uint32_t k, ItemModel& out, int* held) {
        uint32_t art = 0, attr = 0, desc = 0, joint = 0, w = 0;
        if (!d.pointer(list + 4 * k, &art) || !d.pointer(art + 0x10, &desc) || !d.pointer(desc, &joint)) return;
        if (d.pointer(art, &attr) && d.u32(attr + 0x60, &w)) { const float s = f32_of(w); if (s > 0.01f && s < 100.0f) out.scale = s; }
        uint32_t special = 0;
        if (d.pointer(art + 4, &special) && d.u32(special + 4, &w)) { const float r = f32_of(w); if (r > 0 && r < 100) out.ray_max = r; }
        auto m = std::make_unique<HsdModel>();
        if (!m->load_at(canvas, d, joint, base)) return;
        if (held) {
          uint32_t bones = 0, attach = 0;
          d.u32(desc + 4, &bones);
          d.u32(desc + 8, &attach);
          int j = 0;
          if (bones) j = (int)attach;
          else for (uint32_t s = 0; s < attach && j >= 0; ++s) j = child_of(*m, j);
          *held = j >= 0 && j < (int)m->joints().size() ? j : 0;
        }
        out.model = std::move(m);
      };
      ci.data = &d;
      if (f.character == kPeach) {
        // Her articles (ftData +0x48): the turnip, the parasol, Toad; their states' animations.
        auto peach_article = [&](uint32_t k, CharItems::Article& out) {
          article(k, out.item, &out.held);
          uint32_t art = 0, states = 0;
          if (!d.pointer(list + 4 * k, &art) || !d.pointer(art + 0x0C, &states)) return;
          for (uint32_t s = 0; s < 3 && states + 0x10 * (s + 1) <= d.size(); ++s) {
            d.pointer(states + 0x10 * s, &out.anims[s]);
            d.pointer(states + 0x10 * s + 4, &out.matanims[s]);
          }
        };
        peach_article(1, ci.turnip);
        {
          uint32_t art = 0, attr = 0;
          if (d.pointer(list + 4, &art) && d.pointer(art, &attr))
            if (const uint8_t* b = d.bytes(attr, 1)) item_attr0_[0x63] = b[0];
        }
        peach_article(2, ci.parasol);
        peach_article(3, ci.toad);
        items_[f.character] = std::move(ci);
        continue;
      }
      int held = 0;
      article(0, ci.laser, nullptr);
      article(1, ci.blaster, &held);
      article(f.character == kFalco ? 3 : 2, ci.illusion, nullptr);   // ftFx_Init_OnLoad: 2; Falco's OnLoad: 3
      ci.blaster.scale *= 0.85f;   // it_8026BAE8(blaster, 0.85)
      ci.blaster.ray_max = (float)held;   // (the held joint, kept here)
      items_[f.character] = std::move(ci);
    }
  }
  load_common_items(canvas, kinds);
  load_articles(canvas, roster, kinds);
}

// The common items the replay has, from ItCo.dat (itPublicData +4: one article a kind, as a
// fighter's): model, the joint a hand holds, scale (attrs +0x60), spin (attrs +0xC), states.
void EffectWorld::load_common_items(Canvas& canvas, const std::vector<bool>& wanted) {
  common_items_.clear();
  item_archive_.reset();
  if (!disc_.disc_file) return;
  // Every common item's attributes' first byte (how a hand holds it: itGetHoldKind), for the
  // fighters' hold poses, drawn or not.
  {
    std::vector<int> all;
    for (int kind = 0; kind < 0x23; ++kind) if (wanted[(size_t)kind]) all.push_back(kind);
    std::vector<uint8_t> co;
    Archive ar;
    uint32_t pub = 0, lst = 0;
    if (!all.empty() && item_file(co) && ar.load(std::move(co)) && ar.root("itPublicData", &pub) && ar.pointer(pub + 4, &lst))
      for (int kind : all) {
        uint32_t art = 0, attr = 0;
        if (ar.pointer(lst + 4u * (uint32_t)kind, &art) && ar.pointer(art, &attr))
          if (const uint8_t* b0 = ar.bytes(attr, 1)) item_attr0_[kind] = b0[0];
      }
  }
  std::vector<int> kinds;
  for (const CommonItem& c : kCommonItems) if (wanted[(size_t)c.kind]) kinds.push_back(c.kind);
  if (kinds.empty()) return;
  std::vector<uint8_t> bytes;
  if (!item_file(bytes)) return;
  auto a = std::make_unique<Archive>();
  if (!a->load(bytes)) return;
  uint32_t pub = 0, list = 0;
  if (!a->root("itPublicData", &pub) || !a->pointer(pub + 4, &list)) return;
  uint32_t base = 0;
  for (int kind : kinds) {
    uint32_t art = 0, desc = 0, joint = 0, attr = 0, states = 0, w = 0;
    if (!a->pointer(list + 4u * (uint32_t)kind, &art) || !a->pointer(art + 0x10, &desc) || !a->pointer(desc, &joint)) continue;
    CharItems::Article out;
    auto m = std::make_unique<HsdModel>();
    if (!m->load_at(canvas, *a, joint, base)) continue;
    if (!base) base = m->base();
    a->pointer(art + 4, &out.special);
    if (kind == 0x0C && out.special) {   // the Beam Sword's glow (itSword_UnkMotion2_Anim)
      if (a->u32(out.special + 0x10, &w)) sword_glow_[0] = f32_of(w);
      if (a->u32(out.special + 0x14, &w)) sword_glow_[1] = f32_of(w);
      if (a->u32(out.special + 0x18, &w)) sword_glow_frames_ = std::max(1, (int)w);
    }
    if (a->pointer(art, &attr)) {
      if (const uint8_t* b0 = a->bytes(attr, 1)) item_attr0_[kind] = b0[0];
      if (a->u32(attr + 0x60, &w)) { const float sc = f32_of(w); if (sc > 0.01f && sc < 100.0f) out.item.scale = sc; }
      if (a->u32(attr + 0x0C, &w)) out.spin = 0.01f * f32_of(w) * (15.0f * kPi / 180.0f);   // it_80274658: x34 x itCommon +0x68
    }
    uint32_t bones = 0, attach = 0;
    a->u32(desc + 4, &bones);
    a->u32(desc + 8, &attach);
    int j = 0;
    if (bones) j = (int)attach;
    else for (uint32_t k = 0; k < attach && j >= 0; ++k) j = child_of(*m, j);
    out.held = j >= 0 && j < (int)m->joints().size() ? j : 0;
    if (a->pointer(art + 0x0C, &states)) out.states = states;
    if (states)
      for (uint32_t k = 0; k < 8 && states + 0x10 * (k + 1) <= a->size(); ++k) {
        a->pointer(states + 0x10 * k, &out.anims[k]);
        a->pointer(states + 0x10 * k + 4, &out.matanims[k]);
      }
    out.item.model = std::move(m);
    common_items_[kind] = std::move(out);
  }
  item_archive_ = std::move(a);
}

// ---------------------------------------------------------------- the entry and respawn platforms

void EffectWorld::load_platforms(Canvas& canvas) {
  entry_platform_.reset();
  rebirth_platform_.reset();
  rebirth_anim_ = 0;
  uint32_t root = 0, entry = 0, rebirth = 0, joint = 0;
  if (!common_.root_at(0, &root)) return;
  uint32_t base = 0;
  if (common_.pointer(root + 0x40, &entry)) {
    auto m = std::make_unique<HsdModel>();
    if (m->load_at(canvas, common_, entry)) { base = m->base(); entry_platform_ = std::move(m); }
  }
  if (common_.pointer(root + 0x20, &rebirth) && common_.pointer(rebirth, &joint)) {
    auto m = std::make_unique<HsdModel>();
    if (m->load_at(canvas, common_, joint, base)) {
      rebirth_platform_ = std::move(m);
      common_.pointer(rebirth + 4, &rebirth_anim_);
    }
  }
}

// Each fighter coming in on its platform: where it stands (ftCommon_800804EC's offset, x40 x34, is 0
// for the fighters), at the size of its attributes (+0x110 at the start, +0x160 after a KO); the
// start's turned the way the fighter faces (ftCo_800C6408), the respawn's animated from its start
// (ftCo_800D4FF4, played on by Fighter_8006C80C).
// The platform a fighter stands on as it enters or respawns (its accessory, Fighter x20A0), posed
// for this frame; null when it has none.
HsdModel* EffectWorld::pose_platform(Track& t) {
  if (!t.present) return nullptr;
  const int a = t.now.action;
  const bool entry = a == 0x143 || a == 0x144, rebirth = a == 0x0C || a == 0x0D;
  if (!entry && !rebirth) return nullptr;
  HsdModel* m = entry ? entry_platform_.get() : rebirth_platform_.get();
  FighterModel* fm = model_of(t);
  if (!m || !fm) return nullptr;
  m->reset_pose();
  for (auto& j : m->joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
  if (rebirth && rebirth_anim_) {
    int age = 0;   // frames since the respawn began
    for (int32_t g = frame_ - 1; g >= frame_ - 2000; --g) {
      const replay::FighterFrame* p = frames_->at(t.port, t.follower, g);
      if (!p || (p->action != 0x0C && p->action != 0x0D)) break;
      ++age;
    }
    apply_anim_joint(common_, rebirth_anim_, (float)age, *m, true);
  }
  const float size = fm->attribute(entry ? 0x110 : 0x160, 1.0f);
  auto& top = m->pose()[0];
  top.pos[0] = t.now.x; top.pos[1] = t.now.y; top.pos[2] = 0.0f;
  top.scale[0] = top.scale[1] = top.scale[2] = size;
  if (entry) { top.rot[0] = 0.0f; top.rot[1] = kHalfPi * t.now.facing; top.rot[2] = 0.0f; }
  m->compute();
  return m;
}

void EffectWorld::draw_platforms(Canvas& c, const View3D& view) {
  for (Track& t : tracks_)
    if (HsdModel* m = pose_platform(t)) m->draw(c, view);
}

// lbShadow_8000F38C adds the accessory to the fighter's shadow (HSD_ShadowAddObject).
void EffectWorld::draw_platform_silhouette(Canvas& c, const View3D& view, int port, uint8_t grey) {
  use();
  if (!live_ready()) return;
  for (Track& t : tracks_)
    if (t.port == port && !t.follower)
      if (HsdModel* m = pose_platform(t)) m->draw_silhouette(c, view, grey);
}

bool EffectWorld::common_item_kind(int kind) { return common_item(kind) != nullptr; }

const EffectWorld::CharItems* EffectWorld::items_of(int kind) const {
  auto it = items_.find(kind);
  return it == items_.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------- the fighters' models

FighterModel* EffectWorld::model_of(Track& t) {
  if (!lookup_ || !t.present) return nullptr;
  return lookup_(t.port, t.follower, t.now.character);
}

FighterModel* EffectWorld::posed(Track& t) {
  FighterModel* m = model_of(t);
  if (!m || !frames_) return nullptr;
  if (t.posed != frame_ || t.posed_kind != t.now.character) {
    if (!pose_replay_fighter(*m, *frames_, t.port, t.follower, frame_)) return nullptr;
    t.posed = frame_;
    t.posed_kind = t.now.character;
  }
  return m;
}

bool EffectWorld::joint_world(Track& t, int joint, Mtx34& out) {
  FighterModel* m = posed(t);
  if (!m || joint < 0 || (size_t)joint >= m->model().joints().size()) return false;
  out = m->model().joints()[(size_t)joint].world;
  return true;
}

// A fighter joint as generators hang on it (an HSD_JObj of the fighter's): the joint's matrix and
// the fighter's top joint's turn, scale and place.
PsJointRef EffectWorld::joint_ref(int track, int joint) {
  if (track < 0 || (size_t)track >= tracks_.size()) return nullptr;
  Track& t = tracks_[(size_t)track];
  PsJointRef& r = t.joint_refs[joint];
  if (!r) r = std::make_shared<PsJoint>();
  Mtx34 w;
  FighterModel* m = posed(t);
  if (m && joint_world(t, joint, w)) {
    r->mtx = w;
    const HsdModel::Srt& top = m->model().pose()[0];
    std::memcpy(r->root_rot, top.rot, sizeof r->root_rot);
    std::memcpy(r->root_scale, top.scale, sizeof r->root_scale);
    std::memcpy(r->root_pos, top.pos, sizeof r->root_pos);
  }
  return r;
}

void EffectWorld::refresh_joint_refs(Track& t) {
  for (auto it = t.joint_refs.begin(); it != t.joint_refs.end();) {
    if (it->second.use_count() <= 1) { it = t.joint_refs.erase(it); continue; }
    Mtx34 w;
    FighterModel* m = t.present ? posed(t) : nullptr;
    if (m && joint_world(t, it->first, w)) {
      it->second->mtx = w;
      const HsdModel::Srt& top = m->model().pose()[0];
      std::memcpy(it->second->root_rot, top.rot, sizeof top.rot);
      std::memcpy(it->second->root_scale, top.scale, sizeof top.scale);
      std::memcpy(it->second->root_pos, top.pos, sizeof top.pos);
    }
    ++it;
  }
}

bool EffectWorld::keep_gfx(int kind, int from, int to) const {
  // GuardOn's powershield window (ftCo_8009388C: GuardReflect with Ft_MF_KeepGfx): the shield stays.
  if (from == 178 && to == 182) return true;
  const int g = gfx_group(kind, from);
  return g != 0 && g == gfx_group(kind, to);
}

// ---------------------------------------------------------------- a fighter's frame

static bool kind_yoshi(int kind) { return kind == 14; }

void EffectWorld::step_fighter(int index) {
  Track& t = tracks_[(size_t)index];
  const replay::FighterFrame* f = frames_ ? frames_->at(t.port, t.follower, frame_) : nullptr;
  // Popo's death over while Nana still stood (ftCo_800BFD9C, ftCo_800D4F24): she is gone in a puff where she was.
  if (frames_ && t.follower == 1 && t.present && t.now.action > 0x0B) {
    const replay::FighterFrame* was = frames_->at(t.port, 0, frame_ - 1);
    const replay::FighterFrame* now = frames_->at(t.port, 0, frame_);
    if (was && was->action <= 0x0A && (!now || now->action == 0x0B || now->action == 0x0C))
      if (FighterModel* m = model_of(t)) {
        const float at[3] = {t.now.x, t.now.y, 0.0f}, size = common_attr(*m, 0x168, 1.0f) * m->scale();
        ef_sync(0x43F, -1, -1, at, &size, nullptr);
      }
  }
  // Dead or asleep (actions 0 to 0x0B): off the stage, its effects gone with the action change.
  if (!f || f->action <= 0x0B) {
    if (t.present && t.has_gfx) destroy_effects_of(index);
    if (t.present) t.col[1].clear();   // the change to a dead action stops the flag one (ftCo_800C0134)
    if (t.float_gen >= 0) { ps_.kill_id((uint16_t)t.float_gen); t.float_gen = -1; }
    t.trail_count = -1;
    t.present = false;
    t.frozen = false;
    t.timed = false;
    return;
  }
  const bool was = t.present;
  const replay::FighterFrame prev = t.now;
  // The action's frame going back is the action begun again, unless its animation loops by itself
  // (its AObjs: a fall, a run), which is no change: its script is walked again from the start.
  bool wrapped = false;
  if (was && f->action == prev.action && f->character == prev.character && f->action_frame + 1e-3f < prev.action_frame && lookup_)
    if (FighterModel* lm = lookup_(t.port, t.follower, f->character))
      wrapped = lm->motion_loops(f->anim >= 0 ? f->anim : lm->motion_of(f->action));
  // (Struck again on the shield before it moved on: begun again, though its frame is the same.)
  const bool restruck = was && f->action == prev.action && (f->action == 0xB5 || (kind_yoshi(f->character) && f->action == 344)) && f->hitlag > prev.hitlag;
  const bool changed = !wrapped && (!was || f->action != prev.action || f->character != prev.character || f->action_frame + 1e-3f < prev.action_frame || restruck);
  t.late_events = false;
  // In hitlag the action's frame holds (the replay's hitlag count says so where it has one).
  t.frozen = was && !changed && std::fabs(f->action_frame - prev.action_frame) < 1e-4f && (prev.hitlag > 0 || f->hitlag < 0);
  t.now = *f;
  t.present = true;
  FighterModel* m = model_of(t);
  if (!m) return;
  const int kind = f->character;
  if (changed) {
    // The old action's last tick first (Fighter_procAnim runs its script before the input, the
    // physics or the collisions change the action): a dash cut short still makes its dust.
    if (was && !(prev.hitlag > 0) && prev.character == f->character && prev.action > 0x0B) {
      const float rate = t.rate > 0.0f ? t.rate : 1.0f, len = m->action_frames(prev.action);
      float at = prev.action_frame + rate;   // (a run or a walk goes round: its frame starts over)
      if (len > 0.0f && at >= len && m->motion_loops(prev.anim >= 0 ? prev.anim : m->motion_of(prev.action))) at -= len;
      t.script.step(m->data(), at, rate, fighter_event_words, [&](int op, const uint32_t* w, int) { fighter_event(index, op, w, true); });
    }
    // A wavedash: the jump begins, turns into an air dodge and lands within the frame. An effect either has on its first
    // frame that is to go with it (the event's destroy bit) takes the fighter's others along, as in a jump that is seen.
    if (was && prev.action == 0x18 && (f->action == 0x2B || f->action == 0xEC) && prev.character == f->character)
      for (const int a : {0x19, 0xEC})
        if (a != f->action)
          walk_script(m->data(), script_of(*m, a), -1.0f, 1.0f, [&](int op, const uint32_t* w, int, float) { if (op == 10 && (w[0] >> 16 & 1)) t.has_gfx = true; });
    // Fighter_ChangeMotionState: the effects go unless the change keeps them; the sword trail stops.
    const bool keep = was && keep_gfx(kind, prev.action, f->action);
    if (was && t.has_gfx && !keep) destroy_effects_of(index);
    if (sounds_on_ && was && !keep) action_sounds_stop(index);
    if (!keep) { for (int& v : t.cmd_vars) v = 0; t.throw_flags[0] = t.throw_flags[1] = false; }
    t.trail_count = -1;
    // The colour animations: this frame's step (Fighter_procAnim, the old action's), then
    // Fighter_ChangeMotionState's: the flag one stopped (ftCo_800C0134, unless Ft_MF_SkipColAnim)
    // and both a step more (ftCo_800C0408) before the new action's first events start any.
    // An action that ran out of animation changes inside Fighter_procAnim (its callback), before
    // that proc's own step: what the new action's first events start is stepped this frame too.
    // (Unless the action its animation's end leads to was left again at once, by its input check
    // after Fighter_procAnim: DownBound's end enters DownWait, whose input can start a getup attack
    // the same frame; then the last change is a late one.)
    const float len = was ? m->action_frames(prev.action) : 0.0f;
    // (A landing L-cancelled, a getup or a grab sped up: at the speed it plays.)
    t.anim_end_change = was && len > 0.0f && prev.action_frame + (t.rate > 0.0f ? t.rate : 1.0f) >= len - 0.01f;
    if (t.anim_end_change) {
      const int next = anim_end_successor(prev.action);
      // (The state logs: a getup roll out of DownBound shows its first colours at once, a getup
      // attack or a stand-up a frame later.)
      const bool roll = f->action == 0xBC || f->action == 0xBD || f->action == 0xC4 || f->action == 0xC5;
      if (next >= 0 && next != f->action && !roll) t.anim_end_change = false;
      if (prev.action == 0x0C && f->action != 0x0D) t.anim_end_change = false;   // Rebirth's end, then RebirthWait left at once
      if (f->action == 0xFC) t.anim_end_change = false;   // CliffCatch: the collisions' change, whatever it was doing
    }
    if (was && prev.action == 0x18 && (f->action == 0x19 || f->action == 0x1A)) t.anim_end_change = true;   // KneeBend's own count (ftCo_KneeBend_Anim)
    if (was && (prev.action == 0xD5 || prev.action == 0xD7) && f->action == 0xD8) t.anim_end_change = true;   // CatchPull, CatchDashPull: only their end leads to CatchWait
    // Hit: the damage's own change, after everything, begun partway in (no step of its own; the hit's flash has one).
    const bool hurt = was && f->action >= 0x4B && f->action <= 0x5B && f->percent > prev.percent;
    if (hurt) t.anim_end_change = false;
    if (was && (prev.action == 0xB2 || prev.action == 0xB6) && f->action == 0xB3) t.anim_end_change = true;   // GuardOn, GuardReflect's own end (no animation of its own to run out)
    if (was && !t.anim_end_change) step_colanims(index);
    // Fighter_ChangeMotionState first puts the body state back to normal, its blink stopping
    // (ftColl_8007B62C(0)), before the colour animations' reset and step.
    if (t.body_state != 0) {
      t.body_state = 0;
      start_colanim(index, 1, 0);
      // A timer's invincibility still running under it blinks on from here (resetColAnimX408; CliffWait sets its own after the change): what is
      // left when the new action's own start asks for none.
      bool asks = f->hurtbox == 0;
      walk_script(m->data(), script_of(*m, f->action), -1.0f, std::max(0.0f, f->action_frame), [&](int op, const uint32_t*, int, float) { if (op == 26) asks = true; });
      if (!asks && !t.timed && f->action != 0xFD) { t.timed = true; start_colanim(index, 9, 0); }
    }
    // EntryStart -> EntryEnd and Rebirth -> RebirthWait keep their glow (Ft_MF_SkipColAnim).
    // Yoshi's Egg Roll keeps its effects through all its changes, but its dust's colour animation only onto and off the ground.
    const bool roll_turn = kind == 14 && prev.action >= 357 && prev.action <= 362 && f->action != 362 && !(prev.action == 362 && f->action == 357);
    const bool keep_col = (keep && !roll_turn) || (prev.action == 0x143 && f->action == 0x144) || (prev.action == 0x0C && f->action == 0x0D);
    t.smash_col = -1;
    t.smash_held = false;
    // A landing's special fall straight out of the air (a wavedash): EscapeAir came and went in the frame,
    // a change with its own step.
    if (was && f->action == 0x2B && prev.action < 0xE0 && !(prev.action >= 0x23 && prev.action <= 0x25)) step_colanims(index);
    // Its animation ran out and the action that led to was left the same frame, by its input: that one's own change
    // and Fighter_procAnim's step too.
    if (was && !hurt && len > 0.0f && prev.action_frame + (t.rate > 0.0f ? t.rate : 1.0f) >= len - 0.01f && f->action != 0xFC && prev.action != 0x0C) {
      const int next = anim_end_successor(prev.action);
      // (A special's start that ran out, its loop left at once: a Reflector jumped out of.)
      const bool out = prev.action >= 341 && f->action < 341 && f->action != 0x0E && !(f->action >= 0x1D && f->action <= 0x2B);
      if (next >= 0 ? next != f->action : out) step_colanims(index);
    }
    if (was && prev.action == 0x18 && f->action == 0x2B) step_colanims(index);   // (KneeBend's end, then an air dodge into the ground)
    if (was && prev.action == 0xFD && f->action == 0x0E) step_colanims(index);   // (off a ledge and onto the ground at once)
    if (!was || !keep_col || (charge_full(t, frame_) && !charge_full(t, frame_ - 1))) clear_flag_colanim(index);
    // (Only when the new action begins from its animation's start: Fighter_ChangeMotionState. One with no
    // animation, as a shield going up, or carried on from another's frame has no step.)
    // (So has one walk to another, begun where its feet are, and a special begun partway in.)
    const bool carried = was && ((prev.action_frame >= 1.0f && std::fabs(f->action_frame - prev.action_frame - 1.0f) < 0.5f) || (f->action >= 0x0F && f->action <= 0x11 && prev.action >= 0x0F && prev.action <= 0x11) ||
                                  f->action_frame > 2.0f);
    if (!was || (f->action_frame >= 0.0f && !carried && !hurt)) step_colanims(index);
    t.col_stepped = !t.anim_end_change;
  }
  // The script's events since the frame before (from the action's start when it changed).
  // An action an interrupt started began after the items' update (the state log's Beam Sword: the
  // swing's first events take effect a frame later than events within an action, and an item
  // sees the action the fighter was in before).
  t.late_events = changed && was && !t.anim_end_change;
  t.items_saw_action = t.late_events ? prev.action : f->action;
  if (!t.frozen) {
    if (changed) t.script.start(script_of(*m, f->action));
    const float went = f->action_frame - prev.action_frame;
    if (!changed && went > 0.0f) t.rate = went;
    // (Fighter_ChangeMotionState runs the new script's first step itself, counting the frame.)
    const float rate = changed ? 1.0f + std::max(0.0f, f->action_frame) : went > 0.0f ? went : wrapped ? t.rate : 0.0f;
    if (changed) t.rate = 1.0f;
    // (Begun partway in, what it would have made on the way is not made: ftAction_80073354.)
    const bool spawns = !changed || (f->action_frame <= 1.0f && !(was && first_events_passed(kind, prev.action, f->action)));
    t.script.step(m->data(), std::max(0.0f, f->action_frame), rate, fighter_event_words, [&](int op, const uint32_t* w, int) { fighter_event(index, op, w, spawns); });
    // (Its sounds: those of the very frame it begins at are heard. A throw begins a little way in, by the weight thrown.)
    // (Not a grab's that caught someone: the same frame's were the reaching arm's, in the old action's last tick.)
    if (sounds_on_ && !spawns && !(was && (f->action == 0xD5 || f->action == 0xD7)) && !first_events_passed(kind, prev.action, f->action))
      walk_script(m->data(), script_of(*m, f->action), f->action >= 0xDB && f->action <= 0xDE ? -1.0f : f->action_frame - 0.5f, f->action_frame, [&](int op, const uint32_t* w, int, float) { script_sound(index, op, w); });
  }
  if (fox_like(kind) && (f->action == kFxHi || f->action == kFxAirHi)) t.fire_angle = flight_angle(*frames_, t.port, t.follower, frame_);
  if (changed) t.age = 0;
  else if (!t.frozen) ++t.age;
  if (changed) special_entered(index, was ? prev.action : -1);
  if (!t.frozen) step_specials(index, changed, was && prev.character == kind ? prev.action : -1);
  if (changed) common_entered(index, was ? prev.action : -1);
  if (sounds_on_) fighter_sounds(index, changed, was ? &prev : nullptr);
  // Sent flying hard (ftCo_DamageFly_Anim): a puff of smoke behind it every few frames, more often the faster it goes.
  if (f->action < 0x57 || f->action > 0x5B) t.smoke = 0;
  else if (changed || f->percent > prev.percent) t.smoke = smoke_wait(*f) ? 1 : 0;
  else if (t.smoke > 0 && !t.frozen && --t.smoke == 0) {
    const float at[3] = {f->x, f->y, 0.0f}, angle = std::atan2(-prev.kb_vx, prev.kb_vy);
    ef_sync(0x408, -1, -1, at, &angle, nullptr);
    t.smoke = smoke_wait(prev);
  }
  // Kirby touching down (ftKb_SpecialN_800F1DAC): a puff, if he has been up for five frames.
  if (kind == 4 && !f->airborne) {
    const float at[3] = {f->x, f->y, 0.0f};
    if (was && prev.airborne) {   // (counted from the last touchdown)
      if (frame_ - t.grounded > 5) ef_sync(0x49E, -1, -1, at, nullptr, nullptr);
      t.grounded = frame_;
    }
  }
  // Invincibility or intangibility from a timer (Fighter::x198C; Slippi's hurtbox state is the
  // greater of it and the script's body state): as it begins (ftColl_8007B760, ftColl_8007B7A4, an
  // action's own start: CliffWait, Rebirth's end) the blink (entry 9) starts.
  {
    const bool timed = f->hurtbox != 0 && f->hurtbox != t.body_state;
    if (timed && !t.timed) { t.timed = true; start_colanim(index, 9, 0); }
    t.timed = timed;
  }
  // A move's charge full (Charge Shot, Giant Punch, needles, Shadow Ball, Oil Panic), the Rollout's, the Shield
  // Breaker's and the Flare Blade's: their colours.
  if (!changed && charge_full(t, frame_) && !charge_full(t, frame_ - 1)) clear_flag_colanim(index);
  if (changed && kind == 15 && (f->action == 349 || f->action == 357) && prev.action != 349 && prev.action != 357) start_colanim(index, 5, 0);
  if (changed && (kind == 18 || kind == 26) && ((f->action == 342 && prev.action == 341) || (f->action == 346 && prev.action == 345)))
    start_colanim(index, kind == 18 ? 99 : 100, 0);
  // Rolling slower than it hits (ftPr_SpecialS_8013D8E4, from the releases' own animation callbacks): the glow its script
  // started stops, with the hitbox.
  if (!changed && !(prev.hitlag > 0) && kind == 15 && (f->action == 350 || f->action == 358) && prev.action == f->action)
    if (std::fabs(prev.airborne ? prev.air_vx : prev.ground_vx) < f32_of(special_attr(*m, 0xCC))) t.col[1].clear();
  // A smash attack held (ftCo_800DF0D0): its animation stands still, its colours play. Only with A down: an action
  // whose animation stands still by itself (a Rollout ending as it falls) holds nothing.
  if (t.smash_col >= 0 && !changed && !(prev.hitlag > 0) && !(f->hitlag > 0)) {
    const bool still = std::fabs(f->action_frame - prev.action_frame) < 1e-4f;
    if (still && !t.smash_held && !prev.a) t.smash_col = -1;
    else if (still && !t.smash_held) { t.smash_held = true; start_colanim(index, t.smash_col, 0); }
    else if (!still && t.smash_held) { reset_colanim(index, t.smash_col); t.smash_col = -1; t.smash_held = false; }
  }
  // A jump off a wall tech: the action begins again as it lets go of the wall, a step more.
  if (!changed && f->action == 0xCB && f->action_frame <= 0.0f && frames_) {
    const replay::FighterFrame* next = frames_->at(t.port, t.follower, frame_ + 1);
    if (next && next->action == f->action && next->action_frame > 0.0f) step_colanims(index);
  }
  // A tech in place or on a wall (Passive, PassiveWall): its flash (0x78), from the enter function.
  if (changed && (f->action == 0xC7 || f->action == 0xCA)) start_colanim(index, 0x78, 0);
  // The actions that start a colour animation as they begin, stepped at once (they begin inside a
  // proc that steps after them): EntryStart's glow (ft_0C31.c: 0x75), Rebirth's (ft_0D4D.c: 0xA).
  if (changed && was && f->action == 0x0C) tracks_[(size_t)index].col[0].clear();   // a new life: a last hit's sparks are over (fighter.c, ftCo_800C0074)
  if (changed && (f->action == 0x143 || f->action == 0x0C) && start_colanim(index, f->action == 0x0C ? 0x0A : 0x75, 0)) {
    Track& tr = tracks_[(size_t)index];
    tr.col[1].step(fighter_col_, [](int, uint32_t) { return 0; }, nullptr);
  }
  step_shield(index, changed, was ? prev.action : -1);
  // The blaster's commands from the fighter (ftFox_SpecialN_UpdateBlaster, ..._UpdateEndAnimation).
  if (fox_like(kind)) {
    switch (f->action) {
      case kFxNStart: case kFxNLoop: case kFxAirNStart: case kFxAirNLoop:
        t.blaster_shown = 1;
        if (t.cmd_vars[3] == 1) { t.cmd_vars[3] = 0; if (t.barrel != 4) { t.barrel = 1; t.barrel_dir = 1; } }
        break;
      case kFxNEnd: case kFxAirNEnd:
        t.blaster_shown = t.cmd_vars[1];
        if (t.cmd_vars[3] == 2) { t.cmd_vars[3] = 0; if (t.barrel != 0) { t.barrel = 3; t.barrel_dir = -1; } }
        break;
      default: t.blaster_shown = 1; break;
    }
  }
  if (!t.frozen) sample_trail(t);
}

std::vector<Gust>& match_gusts() { return match_shared().gusts; }
namespace { constexpr float kGustPulse = 1.0471976f; }   // 60 degrees a frame, all of the fighters' own

// lb_800119DC at a fighter's joint. `aged`: 1 when it is made before the stage ages the gusts that frame (the script and the
// action's own callbacks), 0 after (its movement, a hit). The models are put back as they were: a match being played goes on
// from what it showed last.
void EffectWorld::joint_gust(const Track& t, FighterModel& m, int32_t frame, int joint, const float* offset, float dx, int aged, int life, float strength, float fade, float pulse) {
  if (joint < 0 || (size_t)joint >= m.model().joints().size()) return;
  const std::vector<HsdModel::Srt> shown = m.shown_pose, step_from = m.step_from;
  const auto visibility = m.visibility;
  const int32_t shown_frame = m.shown_frame, step_from_frame = m.step_from_frame, visibility_frame = m.visibility_frame;
  const int shown_character = m.shown_character;
  Gust g;
  const bool ok = pose_raw(m, *frames_, t.port, t.follower, frame);
  if (ok) {
    const Mtx34& w = m.model().joints()[(size_t)joint].world;
    for (int k = 0; k < 3; ++k) g.at[k] = w.m[k][3] + (offset ? w.m[k][0] * offset[0] + w.m[k][1] * offset[1] + w.m[k][2] * offset[2] : 0.0f);
    g.at[0] += dx;
  }
  m.shown_pose = shown; m.step_from = step_from; m.visibility = visibility;
  m.shown_frame = shown_frame; m.step_from_frame = step_from_frame; m.visibility_frame = visibility_frame;
  m.shown_character = shown_character;
  if (!ok) return;
  g.from = frame - aged; g.aged = aged; g.life = life; g.strength = strength; g.fade = fade; g.pulse = pulse;
  match_gusts().push_back(g);
}

// The gusts the moves' own code makes. (Ganondorf's while he winds up a Warlock Punch have faded before any chain is stepped.)
void EffectWorld::fighter_gusts(const Track& t, FighterModel& m, const replay::FighterFrame& f, int32_t frame, bool changed, float from) {
  const int kind = m.kind(), a = f.action;
  auto hip = [&](int aged, int life, float strength, float fade) { joint_gust(t, m, frame, m.common_bone(kHipN), nullptr, 0.0f, aged, life, strength, fade, kGustPulse); };
  if (fox_like(kind)) {
    if (changed && (a == kFxLwHit || a == kFxAirLwHit)) hip(0, 120, 3.0f, 0.1f);   // ftFx_SpecialLwHit_Enter
  } else if (marth_like(kind)) {
    if (changed && (a == kMsLwHit || a == kMsAirLwHit)) hip(0, 120, 0.9f, 0.02f);   // the counter
    auto looping = [](int s) { return s == kMsNLoop || s == kMsAirNLoop; };
    if (looping(a)) {   // Shield Breaker held: every 30 frames
      int32_t since = 0;
      for (const replay::FighterFrame* b; since < 600 && (b = frames_->at(t.port, t.follower, frame - since - 1)) && looping(b->action);) ++since;
      if (since % 30 == 1) hip(1, 10, 0.5f, 0.05f);
    } else if (((a >= kMsNEnd0 && a <= kMsNEnd1) || (a >= kMsAirNEnd0 && a <= kMsAirNEnd1)) && from < 9.0f && f.action_frame >= 9.0f) {
      hip(1, 120, 0.9f, 0.02f);
    }
  } else if (changed && kind == 25 && (a == 264 || a == 265)) {   // Ganondorf's taunt (ftCo_800DEA28)
    joint_gust(t, m, frame, 0, nullptr, 0.0f, 1, 80, 1.0f, 0.003f, kGustPulse);
  } else if (changed && ((kind == 7 && (a == 361 || a == 363)) || (kind == 19 && (a == 355 || a == 357)))) {   // the transformation
    joint_gust(t, m, frame, 0, nullptr, 0.0f, 1, 120, 0.4f, 0.003f, kGustPulse);
  } else if (changed && kind == 19 && (a == 349 || a == 352)) {   // Farore's Wind
    hip(1, 120, 1.5f, 0.02f);
  }
}

// The stages' own (lb_80011A50): Dream Land's tree, and the steady winds.
void EffectWorld::stage_gusts(int32_t from, int32_t to) {
  if (!frames_) return;
  auto& gusts = match_gusts();
  if (from <= frames_->first) {
    auto steady = [&](float x, float y, float z, float strength, float left, float right) {
      Gust g;
      g.from = frames_->first - 1; g.life = -1; g.box = true;
      g.at[0] = x; g.at[1] = y; g.at[2] = z;
      g.strength = strength; g.pulse = kGustPulse;
      g.area[0] = left; g.area[2] = right;
      gusts.push_back(g);
    };
    switch (frames_->stage) {
      case 7: steady(1, 0, 0, 1.0f, -100000, 100000); break;      // Corneria
      case 14: steady(0.5f, 0, 0, 0.5f, -10000, 10000); break;    // Hyrule Temple
      case 22: steady(-1, 1, -1, 1.0f, -100000, 0); steady(1, 1, -1, 1.0f, 0, 100000); break;   // Venom
      case 24: steady(-1, 0, 0, 1.0f, -100000, 100000); break;    // Big Blue
      default: break;
    }
  }
  // grOldPupupu_802113E0: from the 50th frame of its blowing to the 310th, one of 15 frames every 10.
  if (frames_->stage == 28)
    for (const replay::StageEvent& e : frames_->wind) {
      if (e.frame < from || e.frame > to || (e.what != 1 && e.what != 2)) continue;
      const size_t side = e.what - 1u;
      if (tree_winds_[side][0] >= tree_winds_[side][2]) continue;
      for (int n = 50; n < 320; n += 10) {
        Gust g;
        g.from = e.frame + n - 46; g.life = 15; g.box = true;
        g.at[0] = side ? 1.0f : -1.0f;
        g.strength = 0.5f;
        for (size_t k = 0; k < 4; ++k) g.area[k] = tree_winds_[side][k];
        gusts.push_back(g);
      }
    }
}

// ftCo_8009F834: a script's effect 0x513, 0x514 or 0x515 is a shake (efAsync kind 8), small,
// medium or large. The scripts are walked as step_fighter walks them (from the action's start
// when it changes, held in hitlag), without spawning anything.
// In the air the frame before, struck this frame exactly on a floor: it landed first, and the replay shows only the blow.
bool struck_on_landing(const replay::FighterFrame& was, const replay::FighterFrame& now) {
  if (!was.airborne || !now.airborne || now.hitlag <= was.hitlag || was.hitlag > 1.0f) return false;
  const int on = floor_under(now);
  if (on < 0) return false;
  const StageFloor& l = stage_floors()[(size_t)on];
  return std::fabs(l.y0 + (l.y1 - l.y0) * (now.x - l.x0) / (l.x1 - l.x0) - now.y) < 0.01f;
}

float EffectWorld::throw_release(const Track& victim, const replay::FighterFrame& was, int32_t f) {
  for (const Track& o : tracks_) {
    if (o.port == victim.port || !lookup_) continue;
    const replay::FighterFrame *x = frames_->at(o.port, o.follower, f), *y = x ? frames_->at(o.port, o.follower, f - 1) : nullptr;
    if (!y || x->action < 0xDB || x->action > 0xDE || y->action != x->action) continue;
    FighterModel* m = lookup_(o.port, o.follower, x->character);
    if (!m) continue;
    bool lets_go = false;
    float damage = 0.0f, growth = 0.0f, set = 0.0f, base = 0.0f;
    walk_script(m->data(), script_of(*m, x->action), -1.0f, x->action_frame, [&](int op, const uint32_t* w, int, float at) {
      if (op == 20 && at > y->action_frame) lets_go = true;
      if (op == 34 && ((w[0] >> 23) & 7) == 0) {   // ftAction_80071E04
        damage = (float)(w[0] & 0x7FFFFF); growth = (float)((w[1] >> 14) & 0x1FF); set = (float)((w[1] >> 5) & 0x1FF); base = (float)(w[2] >> 23);
      }
    });
    if (!lets_go) continue;
    // ftColl_80079AB0, at the game's own settings (ftCommonData +0xF4 to +0x120). (ftCo_Throw.c: every victim weighs +0x10C.)
    const float weight = m->common_value(0x10C, 100.0f) * 0.01f, percent = std::floor(was.percent) + damage;
    const float hurt = set > 0.0f ? 1.0f + 0.5f * set : 0.1f * percent + 0.05f * damage * percent;
    const float knockback = 0.01f * growth * (1.4f * (2.0f - 2.0f * weight / (1.0f + weight)) * hurt + 18.0f) + base;
    return std::floor(0.4f * knockback);
  }
  return -1.0f;
}

void EffectWorld::script_quakes(int32_t from_frame, int32_t to_frame, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out) {
  if (!frames_) return;
  if (!lookup_) return;
  for (size_t i = 0; i < tracks_.size(); ++i) {
    Track& t = tracks_[i];
    bool& present = walk.fighters[i].present;
    replay::FighterFrame& prev = walk.fighters[i].prev;
    for (int32_t fr = from_frame; fr <= to_frame; ++fr) {
      const replay::FighterFrame* f = frames_->at(t.port, t.follower, fr);
      if (!f || f->action <= 0x0B) { present = false; continue; }
      const bool changed = !present || f->action != prev.action || f->character != prev.character ||
                           f->action_frame + 1e-3f < prev.action_frame;
      const bool frozen = present && !changed && std::fabs(f->action_frame - prev.action_frame) < 1e-4f &&
                          (prev.hitlag > 0 || f->hitlag < 0);
      // (A move that lands or leaves the ground halfway goes on from its frame: what was before is not run again.)
      const bool goes_on = changed && present && f->character == prev.character && f->action >= 341 && prev.action >= 341 &&
                           f->action_frame >= 3.0f && f->action_frame - prev.action_frame > -0.5f && f->action_frame - prev.action_frame <= 1.5f;
      FighterModel* m = lookup_(t.port, t.follower, f->character);
      // An animation that goes round by itself does not run its script again (Thunder's hit on its user).
      const bool round = present && changed && f->action == prev.action && f->character == prev.character && f->hitlag <= prev.hitlag && m &&
                         m->motion_loops(f->anim >= 0 ? f->anim : m->motion_of(f->action));
      if (round) { prev = *f; continue; }
      const float from = changed && !goes_on ? (present && first_events_passed(f->character, prev.action, f->action) ? 0.0f : -1.0f) : prev.action_frame;
      // What it was doing has run a frame more before it was cut short (a hit, a clash, a landing): the shake due then still comes.
      bool cut = false;
      if (present && (f->action != prev.action || (changed && f->hitlag > prev.hitlag)) && prev.hitlag <= 1.0f && !(prev.action >= 0xEF && prev.action <= 0xF3))
        if (FighterModel* o = lookup_(t.port, t.follower, prev.character))
          walk_script(o->data(), script_of(*o, prev.action), prev.action_frame, prev.action_frame + 1.0f, [&](int op, const uint32_t* w, int, float) {
            const int gfx = op == 10 ? (int)(w[1] >> 16) : 0;
            if (gfx < 0x513 || gfx > 0x515) return;
            cut = true;   // (gone on from by itself, as Luigi's Green Missile and Donkey Kong's cargo hold: early in the frame)
            out.push_back({!(f->hitlag > prev.hitlag) && f->airborne == prev.airborne ? fr - 1 : fr, gfx - 0x512});
          });
      // Landed and struck in one frame: the landing shook first (Bowser's, Young Link's down air).
      if (present && m && f->character == prev.character && struck_on_landing(prev, *f)) {
        const int landing = prev.action >= 65 && prev.action <= 69 ? prev.action + 5 : prev.action == 35 ? 43 : prev.action >= 25 && prev.action <= 34 ? 42 : -1;
        if (landing >= 0)
          walk_script(m->data(), script_of(*m, landing), -1.0f, 0.0f, [&](int op, const uint32_t* w, int, float) {
            const int gfx = op == 10 ? (int)(w[1] >> 16) : 0;
            if (gfx >= 0x513 && gfx <= 0x515) out.push_back({fr, gfx - 0x512});
          });
      }
      prev = *f;
      present = true;
      if (frozen || !m) continue;
      fighter_gusts(t, *m, *f, fr, changed && !goes_on, from);
      walk_script(m->data(), script_of(*m, f->action), from, f->action_frame, [&](int op, const uint32_t* w, int, float) {
        if (op == 58) {   // ftAction_80073118 (Marth's and Roy's counter, Ganondorf's up tilt and Warlock Punch)
          const float k = 0.003906f, offset[3] = {k * (float)(int16_t)(w[1] >> 16), k * (float)(int16_t)(w[1] & 0xFFFF), 0.0f};
          const int life = (int16_t)(w[3] >> 16);
          joint_gust(t, *m, fr, m->bone_joint((int)(w[0] & 0xFF)), offset, 0.0f, 1, life < 0 ? 120 : life, k * (float)(int16_t)(w[2] >> 16),
                     k * (float)(int16_t)(w[2] & 0xFFFF), k * (float)(int16_t)(w[3] & 0xFFFF));
          return;
        }
        // The cape comes out (ftMr_SpecialS_Phys, ftMr_SpecialAirS_Phys: command variable 0).
        if (op == 19 && (m->kind() == 0 || m->kind() == 21) && (f->action == 345 || f->action == 346) && (w[0] >> 24 & 3) == 0 && (w[0] & 0xFFFFFF) == 1)
          joint_gust(t, *m, fr, m->common_bone(kHipN), nullptr, 3.0f * f->facing, 0, 120, f->action == 345 ? 0.9f : 3.0f, f->action == 345 ? 0.02f : 0.1f, kGustPulse);
        if (op != 10) return;
        const int gfx = (int)(w[1] >> 16);
        if (gfx >= 0x513 && gfx <= 0x515 && !(goes_on && cut)) out.push_back({fr, gfx - 0x512});
      });
    }
  }
}

// One script event (ftAction_803C06E8's: 10 an effect, 19 a command variable, 45 the Beam Sword's
// blade, 49 the sword trail).
void EffectWorld::fighter_event(int index, int op, const uint32_t* w, bool spawn) {
  Track& t = tracks_[(size_t)index];
  if (sounds_on_ && spawn) script_sound(index, op, w);
  switch (op) {
    case 10: {   // ftAction_80071028: spawn_gfx_0..4
      if (!spawn) break;
      const int bone = (int)((w[0] >> 18) & 0xFF);
      const bool common = (w[0] >> 17) & 1, destroy = (w[0] >> 16) & 1, unk_bone = (w[0] >> 15) & 1;
      const int gfx = (int)(w[1] >> 16);
      const float k = 0.003906f;
      const float offset[3] = {k * (float)(int16_t)(w[2] >> 16), k * (float)(int16_t)(w[2] & 0xFFFF), k * (float)(int16_t)(w[3] >> 16)};
      const float range[3] = {k * (float)(uint16_t)(w[3] & 0xFFFF), k * (float)(uint16_t)(w[4] >> 16), k * (float)(uint16_t)(w[4] & 0xFFFF)};
      gfx_event(index, gfx, unk_bone ? -1 : bone, common, destroy, offset, range);
      break;
    }
    case 19:   // ftAction_80071820: set_cmd_var
      t.cmd_vars[(w[0] >> 24) & 3] = (int)(w[0] & 0xFFFFFF);
      if (sounds_on_ && spawn) flag_sound(index, (int)(w[0] >> 24 & 3), (int)(w[0] & 0xFFFFFF));
      break;
    // (What an action begun partway in has passed leaves them down: ftAction_80073354.)
    case 21: if (spawn) t.throw_flags[1] = true; break;   // ftAction_80071908
    case 24: if (spawn) t.throw_flags[0] = true; if (sounds_on_ && spawn) thrown_shot_sound(index); break;   // ftAction_80071974
    case 26: {   // ftAction_80071A14: the body state (ftColl_8007B62C), its blink with it
      const int state = (int)(w[0] & 0x3FFFFFF);
      t.body_state = state;
      start_colanim(index, state == 1 ? 3 : state == 2 ? 2 : 1, 0);
      break;
    }
    case 55: {   // ftAction_80072E4C: an effect at TopN (a landing's dust): the floor's own, else the event's
      if (!spawn) break;
      const float zero[3] = {0, 0, 0};
      const int own = floor_gfx(t, 1);
      gfx_event(index, own >= 0 ? own : (int)(w[0] & 0xFFFF), 0, false, false, zero, zero);
      break;
    }
    case 54: {   // ftAction_80072CD8: a step or a dash: the floor's own effect at the foot (ftData +8's +0x13, +0x14)
      const int own = spawn ? floor_gfx(t, 0) : -1;
      FighterModel* m = own >= 0 ? model_of(t) : nullptr;
      if (!m) break;
      const Archive& d = m->data();
      uint32_t ft = 0, list = 0;
      const uint8_t* b = d.root_at(0, &ft) && d.pointer(ft + 8, &list) ? d.bytes(list + 0x13, 2) : nullptr;
      const float zero[3] = {0, 0, 0};
      if (b) gfx_event(index, own, b[(w[0] >> 25) & 1], false, false, zero, zero);
      break;
    }
    case 46:   // ftAction_80072A5C: a colour animation, for so many frames
      start_colanim(index, (int)((w[0] >> 18) & 0xFF), (int)(w[0] & 0x3FFFF));
      break;
    case 56: t.smash_col = (int)(w[1] >> 24) != 0x7B ? (int)(w[1] >> 24) : -1; break;   // ftAction_80073008: a smash may be held
    case 47:   // ftAction_80072ABC: one stops
      reset_colanim(index, (int)((w[0] >> 18) & 0xFF));
      break;
    case 49: {   // ftAction_80072B3C: the sword trail's count (-1 off) and whether an item's sword
      int count = (int)(w[0] & 0x1FFFFFF);
      if (count & 0x1000000) count -= 0x2000000;
      t.trail_count = count;
      t.trail_item = (w[0] >> 25) & 1;   // the held Beam Sword's (ftCo_800C2FD8)
      break;
    }
    case 45: {   // ftAction_800729D4: the held Beam Sword's blade, longer or back, over so many frames
      const int mode = (int)((w[0] >> 24) & 3);
      const float frames = (float)((w[0] >> 14) & 0x3FF);
      SwordSim* s = mode <= 1 && frames > 0.0f ? held_sword(t.port) : nullptr;
      if (!s) break;
      // ftCommon_8007EEC8 -> it_80284FC4: from 1 to n/256; ftCommon_8007EF5C -> it_80285024: back to 1.
      const float to = mode == 0 ? (float)(w[0] & 0x3FFF) * 0.00390625f : 1.0f;
      if (t.late_events) { s->pend_mode = mode; s->pend_to = to; s->pend_frames = frames; break; }
      if (mode == 0) s->len.value = 1.0f;
      s->len.go(to, frames);
      break;
    }
    default: break;
  }
}

// ftCo_8009F834: an effect from a fighter's script, on part `part` (-1: ftData's own bone).
void EffectWorld::gfx_event(int index, int gfx, int part, bool common, bool destroy, const float offset[3], const float range[3]) {
  Track& t = tracks_[(size_t)index];
  FighterModel* m = model_of(t);
  if (!m) return;
  if (destroy) t.has_gfx = true;
  // Part 0x8D: ftData +0x54's five parts in turn (a burning fighter's flames); 0x8E: ftData +8's +0x10.
  int joint = 0;
  if (part == 0x8D || part == 0x8E) {
    const Archive& d = m->data();
    uint32_t ft = 0, list = 0, w = 0;
    if (d.root_at(0, &ft)) {
      if (part == 0x8D && d.pointer(ft + 0x54, &list) && d.u32(list + 4u * (uint32_t)t.burn_part, &w)) joint = std::max(0, m->bone_joint((int)w));
      if (part == 0x8E && d.pointer(ft + 8, &list)) { if (const uint8_t* b = d.bytes(list + 0x10, 1)) joint = std::max(0, m->bone_joint(b[0])); }
    }
    if (part == 0x8D && ++t.burn_part >= 5) t.burn_part = 0;
    if (joint < 0 || joint >= (int)m->model().joints().size()) joint = 0;
  } else {
    joint = part < 0 ? 0 : part > 0x8E ? 0 : common ? m->common_bone(part) : std::max(0, m->bone_joint(part));
  }
  auto randomized = [&](float out[3]) {   // the offset spread by the range (three HSD_Randf, x y z)
    for (int k = 0; k < 3; ++k) out[k] = offset[k];
    for (int k = 0; k < 3; ++k) {
      const float own = ps_.randf();
      out[k] += 2.0f * range[k] * ((dice_on_ ? (float)roll() / 65536.0f : own) - 0.5f);
    }
  };
  auto world = [&](const float local[3], float out[3]) -> bool {   // lb_8000B1CC
    Mtx34 w;
    if (!joint_world(t, joint, w)) return false;
    w.apply(local, out);
    return true;
  };
  const float facing = t.now.facing;
  const float floor_angle = 0.0f;   // the floor's slope: the replay does not have it
  float p[3], at[3];
  if (gfx < 0x250 || gfx / 1000 == 0x1E) {
    randomized(p);
    if (world(p, at)) ef_sync(gfx, index, joint, at, nullptr, nullptr);
    return;
  }
  switch (gfx) {
    case 0x402: case 0x403: case 0x409: case 0x412: case 0x413: case 0x414: case 0x422: case 0x487: case 0x4D1:
    case 0x4E5: case 0x4E6: case 0x4FE: case 0x500: case 0x501: case 0x502:
      ef_sync(gfx, index, joint, nullptr, nullptr, nullptr);
      return;
    case 0x446: case 0x448: case 0x4E1:   // carried at the script's offset from the joint
      ef_sync(gfx, index, joint, offset, nullptr, nullptr);
      return;
    case 0x49D: {
      const float a = 0.017453292f * (256.0f * range[0]);
      if (world(offset, at)) ef_sync(gfx, index, joint, at, &facing, &a);
      return;
    }
    case 0x415: case 0x41E: case 0x428: case 0x429: case 0x42A: {
      const float a = common_attr(*m, 0x168, 1.0f);
      ef_sync(gfx, index, joint, nullptr, &a, nullptr);
      return;
    }
    case 0x495: ef_sync(gfx, index, joint, nullptr, &facing, nullptr); return;
    case 0x438: case 0x439: {
      const float s = m->scale() * common_attr(*m, 0x144, 1.0f);
      ef_sync(0x438, index, joint, nullptr, &s, nullptr);
      return;
    }
    case 0x423: case 0x424: case 0x4C1: case 0x4C2: case 0x4C4: case 0x4C5:
      ef_sync(gfx, index, joint, nullptr, &floor_angle, nullptr);
      return;
    default: break;
  }
  randomized(p);
  if (!world(p, at)) return;
  switch (gfx) {
    case 0x3E8: { const float a = ftcommon_fall_; ef_sync(gfx, index, joint, at, &a, nullptr); return; }
    case 0x3E9: case 0x3EA: case 0x3EB: case 0x3EC: case 0x3F3: case 0x3F4: case 0x3F6: case 0x3FA: case 0x3FB: case 0x3FC:
    case 0x405: case 0x407: case 0x40C: case 0x40D: case 0x40E: case 0x40F: case 0x410: case 0x411: case 0x416: case 0x41C:
    case 0x41D: case 0x41F: case 0x421: case 0x425: case 0x426: case 0x44B: case 0x4E2: case 0x4E3: case 0x4E4:
      ef_sync(gfx, index, joint, at, nullptr, nullptr);
      return;
    case 0x404: case 0x406: {
      const float a = t.now.airborne ? 0.0f : floor_angle;
      ef_sync(gfx, index, joint, at, &a, nullptr);
      return;
    }
    case 0x3ED: case 0x3EF: case 0x3F0: case 0x3F1: case 0x3F2: case 0x3F5: case 0x3FE: case 0x400: case 0x401: case 0x4D9:
      ef_sync(gfx, index, joint, at, &facing, nullptr);
      return;
    case 0x3F7: case 0x3F8: case 0x3F9: case 0x3FD: case 0x3FF: {
      const float a = t.now.airborne ? 0.0f : floor_angle;
      ef_sync(gfx, index, joint, at, &facing, &a);
      return;
    }
    default: return;   // 0x513..0x515 shake the camera; the game makes nothing of others
  }
}

// What the common states' code spawns as they begin (not their scripts): EntryStart's beam
// (ft_0C31.c: efAsync 0x43E on the fighter's root, at its size), a fall's bounce on the floor
// (DownBoundU/D: 0x406, turned to the floor), a tech's flash (Passive, PassiveStandF/B,
// PassiveWall: 0x41D where it stands), a grab's as it takes hold (0x41D at the grabber's ThrowN), a
// ledge catch's sparkle (0x41C at the ledge).
// ftCo_Damage_SetMv8FromKbThreshold.
int EffectWorld::smoke_wait(const replay::FighterFrame& f) const {
  const float v = std::sqrt(f.kb_vx * f.kb_vx + f.kb_vy * f.kb_vy);
  if (v < smoke_speed_[0]) return 0;
  return v < smoke_speed_[2] ? smoke_wait_[0] : v < smoke_speed_[3] ? smoke_wait_[1] : v < smoke_speed_[4] ? smoke_wait_[2] : smoke_wait_[3];
}

void EffectWorld::common_entered(int index, int prev_action) {
  Track& t = tracks_[(size_t)index];
  FighterModel* m = model_of(t);
  if (!m) return;
  const int a = t.now.action;
  // Peach's float (her state 341): its sparkle, bank 0's command list 286, as the float
  // begins (efSync 0x4D4 on TransN); stopped as it ends (its particles live on).
  if (t.float_gen >= 0 && !(t.now.character == kPeachKind && a == kPeFloat)) { ps_.kill_id((uint16_t)t.float_gen); t.float_gen = -1; }
  if (t.now.character == kPeachKind && a == kPeFloat) {
    if (ParticleSystem::Generator* g = ps_.generator_attached(0, 0, 0x11E, joint_ref(index, m->common_bone(kTransN)))) t.float_gen = g->idnum;
  }
  const float pos[3] = {t.now.x, t.now.y, 0.0f}, floor_angle = 0.0f;
  switch (a) {
    case 0x143: { const float s = m->scale(); ef_sync(0x43E, index, kTopN, nullptr, &s, nullptr); break; }
    case 0xB7: case 0xBF: {   // (and ftCo_800978D4's own, 0x407 or the floor's)
      ef_sync(0x406, index, -1, pos, &floor_angle, nullptr);
      const float zero[3] = {0, 0, 0};
      const int own = floor_gfx(t, 2);
      gfx_event(index, own >= 0 ? own : 0x407, 0, false, false, zero, zero);
      break;
    }
    case 0xCA: case 0xCB: case 0xCC: {   // on a wall (its back to it) or a ceiling: at the body's edge
      float lo[2], hi[2], at[3] = {pos[0], pos[1], 0.0f};
      if (body_box(t, lo, hi)) {
        if (a == 0xCC) at[1] += hi[1];
        else { at[0] += t.now.facing > 0 ? lo[0] : hi[0]; at[1] += 0.5f * (lo[1] + hi[1]); }
      }
      ef_sync(0x41D, index, -1, at, nullptr, nullptr);
      break;
    }
    case 0xC7: case 0xC8: case 0xC9: ef_sync(0x41D, index, -1, pos, nullptr, nullptr); break;
    case 0xFC: {   // CliffCatch: the sparkle at the ledge caught (0x41C), the one nearest
      const std::array<float, 2>* best = nullptr;
      float bd = 1e30f;
      for (const auto& l : ledges_) {
        const float d = (l[0] - t.now.x) * (l[0] - t.now.x) + (l[1] - t.now.y) * (l[1] - t.now.y);
        if (d < bd) { bd = d; best = &l; }
      }
      if (best && bd < 40.0f * 40.0f) {
        const float at[3] = {(*best)[0], (*best)[1], 0.0f};
        ef_sync(0x41C, -1, -1, at, nullptr, nullptr);
      }
      break;
    }
    // A grab holding (CatchWait, from CatchPull, CatchDashPull; a pummel or a throw asked for at once goes
    // through it the same frame): the flash at ThrowN.
    case 0xD8: case 0xD9: case 0xDB: case 0xDC: case 0xDD: case 0xDE:
      if (prev_action == 0xD5 || prev_action == 0xD7) {
        Mtx34 w;
        if (joint_world(t, m->common_bone(0x34), w)) {
          const float at[3] = {w.m[0][3], w.m[1][3], w.m[2][3]};
          ef_sync(0x41D, index, -1, at, nullptr, nullptr);
        }
      }
      break;
    // A wall or a ceiling struck in a tumble (ftCo_800C18A8), and Ness off one: turned to the surface,
    // which the way it was going and the way it goes on give.
    case 0xF7: case 0xF8: case 366: {
      if (a == 366 && t.now.character != 8) break;
      const replay::FighterFrame* p2 = frames_ ? frames_->at(t.port, t.follower, frame_ - 2) : nullptr;
      const replay::FighterFrame* p1 = frames_ ? frames_->at(t.port, t.follower, frame_ - 1) : nullptr;
      float nx = 0, ny = a == 0xF8 ? -1.0f : 0.0f;
      if (a != 0xF8) nx = p1 && p2 && p1->x < p2->x ? 1.0f : -1.0f;
      const float angle = std::atan2(-nx, ny);
      float lo[2], hi[2], at[3] = {pos[0], pos[1], 0.0f};
      if (body_box(t, lo, hi)) {
        if (ny != 0) at[1] += hi[1];
        else { at[0] += nx > 0 ? lo[0] : hi[0]; at[1] += 0.5f * (lo[1] + hi[1]); }
      }
      ef_sync(0x406, index, -1, at, &angle, nullptr);
      break;
    }
    default: break;
  }
  // Out of Yoshi's egg (ftCo_YoshiEgg_Anim): its shards; and Yoshi putting his shield away or done rolling
  // (ftYs_Init_8012BE3C; not when he jumps, drops or is hit out of it), hit out of the Egg Roll (fn_8012EDE8).
  const bool shell = t.now.character == 14 && ((a == 343 && prev_action >= 341 && prev_action <= 346) ||
                                               ((prev_action == 0xE9 || prev_action == 0xEA) && !(a >= 341 && a <= 346)) ||
                                               (prev_action >= 357 && prev_action <= 362 && prev_action != 359 && (a < 356 || a > 363)));
  if ((prev_action == 0x115 && a != 0x115) || shell) {
    const float size = common_attr(*m, 0xBC, 1.0f);
    ef_sync(0x4CF, index, -1, pos, &size, nullptr);
  }
}

// What the specials' code spawns as their states begin (their accessory callbacks, run as the frame
// ends), once the fighter has no effects of its own up (x2219_b0).
void EffectWorld::special_entered(int index, int prev_action) {
  Track& t = tracks_[(size_t)index];
  const int kind = t.now.character, a = t.now.action;
  const int g_now = gfx_group(kind, a), g_prev = prev_action >= 0 ? gfx_group(kind, prev_action) : -1;
  auto spawn_on = [&](int gfx, int part, const float* f1) {
    if (t.has_gfx) return;
    FighterModel* m = model_of(t);
    if (!m) return;
    last_made_ = -1;
    ef_sync(gfx, index, m->common_bone(part), nullptr, f1, nullptr);
    t.has_gfx = true;
    for (size_t i = made_from_; i < live_.size(); ++i) live_[i].hitlag_pause = true;   // Fighter_SetEffectHitlagCallbacks
  };
  const float facing = t.now.facing;
  if (fox_like(kind)) {
    if (g_now == g_prev) return;
    switch (g_now) {
      case 1:   // the blaster comes out: a new one
        if (a == kFxNStart || a == kFxAirNStart) { t.blaster_shown = 1; t.recoil = t.barrel = t.barrel_dir = 0; }
        break;
      case 3: spawn_on(0x48D, kTopN, &facing); break;               // ftFx_SpecialS_CreateGFX
      case 5: spawn_on(0x48B, kTransN, nullptr); break;             // ftFx_SpecialHi_CreateChargeGFX
      case 6: spawn_on(0x48C, kHipN, nullptr); break;               // ftFx_SpecialHi_CreateLaunchGFX
      case 7: spawn_on(0x489, kHipN, nullptr); break;               // ftFx_SpecialLw_CreateStartGFX
      case 8: destroy_effects_of(index); spawn_on(0x488, kHipN, nullptr); break;   // ..._CreateLoopGFX
      case 9: spawn_on(0x48A, kHipN, nullptr); break;               // ..._CreateReflectGFX
      default: break;
    }
    if (a == kFxHiBound) {   // ftFox_SpecialHiBound_SetVars: dust where it bounced
      const float pos[3] = {t.now.x, t.now.y, 0.0f}, floor_angle = 0.0f;
      ef_sync(0x406, index, -1, pos, &floor_angle, nullptr);
      t.has_gfx = true;
    }
    if (g_now == 2 && (prev_action == kFxNLoop || prev_action == kFxAirNLoop)) t.cmd_vars[1] = 1;
    return;
  }
  if (marth_like(kind)) {
    const bool roy = kind == kRoy;
    if (g_now == 2 && g_prev != 2) {   // ftMs_SpecialN_801365A8 / _8013666C: the Shield Breaker's release
      const bool air = a == kMsAirNEnd0 || a == kMsAirNEnd1;
      spawn_on(roy ? (air ? 0x512 : 0x511) : (air ? 0x4F3 : 0x4F2), kTopN, nullptr);
    }
    if (g_now == 4 && g_prev != 4) spawn_on(roy ? 0x510 : 0x4F1, kRShoulderN, &facing);   // the Counter's flash
  }
}

// The rest of the cast's (effects_specials.h).
void EffectWorld::step_specials(int index, bool changed, int prev_action) {
  Track& t = tracks_[(size_t)index];
  const int kind = t.now.character, a = t.now.action;
  if (a < 341) return;
  FighterModel* m = model_of(t);
  if (!m) return;
  // The Final Cutter comes down (fn_800F21E8: efLib_SetFlags): its blade goes.
  if (kind == 4 && changed && (a == 388 || a == 392))
    for (Instance& in : live_)
      if (in.parent == index && in.update == Update::Cutter) { in.lifetime = 0xB; in.request = 65; in.update = in.param != 0 ? Update::RotYFromDir : Update::None; }
  for (const SpecialEffect& e : kSpecialEffects) {
    if (e.kind != kind && e.kind2 != kind) continue;
    auto of = [&](int s) { for (int v : e.state) if (v >= 0 && v == s) return true; return false; };
    if (!of(a)) continue;
    const bool began = changed && (prev_action == a || !of(prev_action));
    bool now = false;
    switch (e.when) {
      case SpecialEffect::Enter: now = began; break;
      case SpecialEffect::Next: now = t.age == 1; break;
      case SpecialEffect::Every: now = t.age > 0; break;
      case SpecialEffect::EveryN: {
        const int n = (int)special_attr(*m, e.value);
        now = t.age > 0 && n > 0 && n < 1000 && (t.age - 1) % n == 0;
        break;
      }
      case SpecialEffect::Var: {
        int& v = t.cmd_vars[e.index & 3];
        if ((e.flags & SpecialEffect::Later) && v == e.value) { v = -e.value; break; }
        now = (e.flags & SpecialEffect::Later) ? v == -e.value : e.value ? v == e.value : v != 0;
        if (now && !(e.flags & SpecialEffect::Keep)) v = 0;
        break;
      }
      case SpecialEffect::Throw: now = t.throw_flags[e.index & 1]; if (now) t.throw_flags[e.index & 1] = false; break;
    }
    if (!now) continue;
    if ((e.flags & SpecialEffect::Fresh) && t.has_gfx) destroy_effects_of(index);
    if ((e.flags & SpecialEffect::Toggle) && t.has_gfx) { destroy_effects_of(index); continue; }
    if ((e.flags & SpecialEffect::Free) && t.has_gfx) continue;
    const int joint = e.part < 0 ? -1 : (e.flags & SpecialEffect::Common) ? m->common_bone(e.part) : std::max(0, m->bone_joint(e.part));
    const int joint2 = e.part2 < 0 ? -1 : std::max(0, m->bone_joint(e.part2));
    float at[3] = {t.now.x, t.now.y, 0.0f};
    if (e.flags & SpecialEffect::AtJoint) {
      Mtx34 w;
      if (!joint_world(t, joint, w)) continue;
      for (int k = 0; k < 3; ++k) at[k] = w.m[k][3];
      if (e.gfx == 0x486) at[2] = 0.0f;   // the Charge Shot's place
    }
    if (e.gfx == 0x4C3) at[1] += f32_of(special_attr(*m, 0xD0)) + f32_of(special_attr(*m, 0xCC));   // over Pikachu's head
    if (e.spread > 0) for (int k = 0; k < 2; ++k) at[k] += 2.0f * e.spread * ps_.randf() - e.spread;
    float number = 0.0f;
    const float flat = 0.0f;
    if (e.flags & SpecialEffect::Facing) number = t.now.facing;
    else if (e.flags & SpecialEffect::EggSize) number = common_attr(*m, 0xBC, 1.0f);
    else if (e.when == SpecialEffect::Throw && e.value) number = 0.017453292f * f32_of(special_attr(*m, e.value));   // the Kick's flame, in the air
    const bool placed = (e.flags & (SpecialEffect::AtJoint | SpecialEffect::AtSelf)) != 0;
    ef_sync(e.gfx, index, joint, placed ? at : nullptr, &number, (e.flags & SpecialEffect::Flat) ? &flat : nullptr, joint2);
    if (e.flags & SpecialEffect::Sets) t.has_gfx = true;
    if (e.flags & SpecialEffect::Pause) for (size_t i = made_from_; i < live_.size(); ++i) live_[i].hitlag_pause = true;
  }
  // Mewtwo's Shadow Ball full (ftMt_SpecialNLoop_Anim), over its head.
  if (kind == 16 && changed && ((a == 343 && prev_action == 342) || (a == 348 && prev_action == 347))) {
    Mtx34 w;
    const float up[3] = {0.0f, 7.0f, 0.0f};
    float at[3];
    if (joint_world(t, 0, w)) { w.apply(up, at); ef_sync(0x1B, index, -1, at, nullptr, nullptr); }
  }
  // The Rollout back on the ground (ftPr_SpecialAirNChargeRelease_Coll).
  if (kind == 15 && changed && a == 350 && prev_action == 358) {
    const float at[3] = {t.now.x, t.now.y, 0.0f}, flat = 0.0f;
    ef_sync(0x3FF, index, -1, at, &t.now.facing, &flat);
  }
}

// mpColl_LoadECB_JObj: the box around six of its joints (ftData +0x44: their numbers, and at +0xC how
// much higher its sides' corners are), 2 more each way.
bool EffectWorld::body_box(Track& t, float lo[2], float hi[2]) {
  FighterModel* m = posed(t);
  if (!m) return false;
  const Archive& d = m->data();
  uint32_t ft = 0, box = 0, w = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 0x44, &box)) return false;
  bool any = false;
  for (uint32_t i = 0; i < 6; ++i) {
    const uint8_t* b = d.bytes(box + 2 * i, 2);
    Mtx34 j;
    if (!b || !joint_world(t, m->bone_joint(b[0] << 8 | b[1]), j)) continue;
    const float p[2] = {j.m[0][3] - t.now.x, j.m[1][3] - t.now.y};
    for (int k = 0; k < 2; ++k) { lo[k] = any ? std::min(lo[k], p[k]) : p[k]; hi[k] = any ? std::max(hi[k], p[k]) : p[k]; }
    any = true;
  }
  if (!any) return false;
  for (int k = 0; k < 2; ++k) { lo[k] -= 2.0f; hi[k] += 2.0f; }
  lo[1] = std::max(0.0f, lo[1]);
  if (d.u32(box + 0xC, &w)) { const float up = 2.0f * f32_of(w) * m->scale(); if (std::fabs(up) < 50.0f) { lo[1] += 0.5f * up; hi[1] += 0.5f * up; } }
  return true;
}

const replay::ItemFrame* EffectWorld::item_on(int32_t frame, uint32_t spawn) const {
  if (!frames_ || frame < frames_->first || (size_t)(frame - frames_->first) >= frames_->items.size()) return nullptr;
  for (const replay::ItemFrame& b : frames_->items[(size_t)(frame - frames_->first)]) if (b.spawn == spawn) return &b;
  return nullptr;
}

PsJointRef EffectWorld::item_ref(const replay::ItemFrame& it) {
  PsJointRef& j = item_joints_[it.spawn];
  if (!j) j = std::make_shared<PsJoint>();
  j->mtx = Mtx34();
  j->mtx.m[0][3] = it.x; j->mtx.m[1][3] = it.y; j->mtx.m[2][3] = 0.0f;
  j->root_pos[0] = it.x; j->root_pos[1] = it.y; j->root_pos[2] = 0.0f;
  return j;
}

// What a special makes with its item: Sheik's needles (shootNeedles) and Samus's missiles
// (ftSs_SpecialS_8012A074) where they leave, Peach's pull (setupVeg) at her feet.
void EffectWorld::item_effects(int32_t frame) {
  if (!frames_ || frame <= frames_->first || (size_t)(frame - frames_->first) >= frames_->items.size()) return;
  const auto& now = frames_->items[(size_t)(frame - frames_->first)];
  const auto& before = frames_->items[(size_t)(frame - 1 - frames_->first)];
  // What the items' own code makes (it/kinds/it*.c), each on the item or where it is.
  for (size_t i = 0; i < live_.size();)
    if ((live_[i].item && !item_on(frame, live_[i].item - 1)) || (live_[i].item_owner && !item_on(frame, live_[i].item_owner - 1))) live_.erase(live_.begin() + (std::ptrdiff_t)i);
    else ++i;
  // One that is gone (Item_8026A8EC): what its kind ends with, its time up or something struck; past the blast zones none.
  for (const replay::ItemFrame& b : before) {
    auto facts = item_facts_.find(b.kind);
    if (facts == item_facts_.end() || item_on(frame, b.spawn)) continue;
    // (A bomb is gone after its burst, a hookshot put away; an arrow makes it only as its time in the ground is up, itLinkarrow_UnkMotion4_Anim.)
    if (b.kind == 0x3A || b.kind == 0x3B || b.kind == 0x3E || b.kind == 0x3F || b.kind == 0x60) continue;
    const bool over = b.timer <= 1.0f;
    if (!over && (b.kind == 0x3C || b.kind == 0x3D)) continue;
    const float at[3] = {over ? b.x : b.x + b.vx, over ? b.y : b.y + b.vy, 0.0f};
    if (at[0] < blast_[0] || at[0] > blast_[1] || at[1] > blast_[2] || at[1] < blast_[3]) continue;
    const int gfx = facts->second.ends[over ? 0 : 1];
    if (gfx > 0) ef_sync(gfx, -1, -1, at, nullptr, nullptr);
  }
  for (auto j = key_joints_.begin(); j != key_joints_.end();) {
    if (item_on(frame, j->first)) { ++j; continue; }
    for (auto& r : j->second) if (r.second) ps_.kill_attached(r.second.get());
    j = key_joints_.erase(j);
  }
  for (const replay::ItemFrame& it : now) {
    article_keys(it, frame);
    const replay::ItemFrame* b = item_on(frame - 1, it.spawn);
    const bool made = !b, entered = !b || b->state != it.state;
    const float at[3] = {it.x, it.y, 0.0f}, one = 1.0f;
    auto on = [&](int bank, int gid) { return ps_.generator_attached(0, bank, gid, item_ref(it)); };
    auto gone = [&]() { auto j = item_joints_.find(it.spawn); if (j != item_joints_.end()) ps_.kill_attached(j->second.get()); };
    // Bounced (it_8027781C): the way it goes up or across turned about.
    const replay::ItemFrame* bb = b ? item_on(frame - 2, it.spawn) : nullptr;
    // Caught without stopping to pick it up (fn_800D6F58: in the air, or with an attack): a glint at the hand. Picking
    // one up (LightGet, HeavyGet) has its own in the script.
    if (b && it.owner >= 0) {
      int by = -1;
      float nearest = 1e30f;
      for (size_t i = 0; i < tracks_.size(); ++i) {
        const Track& t = tracks_[i];
        const float d = (t.now.x - it.x) * (t.now.x - it.x) + (t.now.y - it.y) * (t.now.y - it.y);
        if (t.present && t.port == it.owner && d < nearest) { nearest = d; by = (int)i; }
      }
      FighterModel* m = by >= 0 ? model_of(tracks_[(size_t)by]) : nullptr;
      if (m && tracks_[(size_t)by].now.action != 0x5C && tracks_[(size_t)by].now.action != 0x5D) {
        auto in_hand = [&](const replay::ItemFrame& i) { uint8_t a0; return item_in_hand(i) || own_item_in_hand(*m, i, &a0); };
        const float zero[3] = {0, 0, 0};
        if (in_hand(it) && !in_hand(*b)) gfx_event(by, 0x422, 0x8E, false, false, zero, zero);
      }
    }
    const bool bounced = bb && ((b->y < bb->y && it.y > b->y) || (b->x - bb->x) * (it.x - b->x) < -1e-4f);
    switch (it.kind) {
      case 1: case 2: if (entered && b && (it.state == 6 || it.state == 7)) ef_sync(0x427, -1, -1, at, nullptr, nullptr); break;   // a crate, a barrel broken: splinters
      case 3: if (entered && b && it.state == 6) ef_sync(0x4D0, -1, -1, at, nullptr, nullptr); break;   // an egg's shell
      case 0x30: if (bounced) ef_sync(0x47B, -1, -1, at, nullptr, nullptr); break;   // Mario's fireball
      case 0x69: if (bounced) ef_sync(0x508, -1, -1, at, nullptr, nullptr); break;   // Luigi's
      case 0x33:   // Kirby's Hammer: its trail, on the ground or in the air
        if (made) {
          const replay::FighterFrame* k = it.owner >= 0 ? frames_->at(it.owner, 0, frame) : nullptr;
          if (Instance* in = create(k && k->airborne ? 0x138F : 0x138E, at)) {
            in->item = it.spawn + 1;
            in->attach_orient = true;
            pose(*in);
            fire_keys(*in, 0, 0, true);
          }
        }
        break;
      case 0x56:   // Yoshi's egg breaking
        if (entered && it.state == 2) { ef_sync(0x4CE, -1, -1, at, nullptr, nullptr); ef_sync(0x4CF, -1, -1, at, &one, nullptr); for (size_t i = made_from_; i < live_.size(); ++i) live_[i].item_owner = it.spawn + 1; }
        break;
      case 0x59: case 0x5B: if (made) on(7, 0x1B58); break;   // the Thunder Jolt along the ground
      case 0x5E:   // the Charge Shot: held, then (full) flying
        if (made && !it.misc[2]) on(2, 0x7D4);
        if (it.misc[2] && b && !b->misc[2]) gone();
        if (it.misc[2] && it.misc[3] >= 7 && (frame % 3) == 0) { on(2, 0x7D2); on(2, 0x7D3); }
        break;
      case 0x5F:   // a missile's smoke, and going off: the homing one, the Super Missile
        if (made) on(2, it.misc[0] ? 0x7DB : 0x7DE);
        if (entered && it.state >= 2) { gone(); ef_sync(it.state == 2 ? 0x40C : 0x40E, -1, -1, at, nullptr, nullptr); }
        break;
      case 0x5D: if (entered && it.state == 3) ef_sync(0x40C, -1, -1, at, nullptr, nullptr); break;   // Samus's bomb
      case 0x3A: case 0x3B: if (entered && it.state == 5) ef_sync(0x40E, -1, -1, at, nullptr, nullptr); break;   // Link's bombs
      case 0x51: if (entered && it.state == 2) ef_sync(0x40C, -1, -1, at, nullptr, nullptr); break;   // the Thunder on the ground
      case 0x3E: case 0x3F: case 0x60:   // a hookshot or the Grapple Beam in a wall
        if (entered && b && it.state == 6) { ef_sync(0x41C, -1, -1, at, nullptr, nullptr); ef_sync(0x3F1, -1, -1, at, &it.facing, nullptr); }
        break;
      case 0x64: {   // Bowser's breath: a flame's own picture, from the frame after it is made (itKoopaFlame_UnkMotion0_Anim)
        if (!b || item_on(frame - 2, it.spawn)) break;
        // Which of the four depends on the flame before (ftKoopa's table): the breath's flames, from its first.
        auto flames = [&](int32_t g) {
          if (g < frames_->first) return false;
          for (const replay::ItemFrame& x : frames_->items[(size_t)(g - frames_->first)]) if (x.kind == 0x64 && x.owner == it.owner) return true;
          return false;
        };
        int32_t g = frame - 1;
        while (frame - g < 600 && flames(g - 1)) --g;
        int which = 0;
        for (; g < frame; ++g)
          for (const replay::ItemFrame& x : frames_->items[(size_t)(g - frames_->first)]) {
            if (x.kind != 0x64 || x.owner != it.owner || item_on(g - 1, x.spawn)) continue;
            const uint32_t r = frame_seed(g - frames_->first);
            which = which == 1 || which == 2 || !(r & 1) ? ((r & 2) ? 3 : 0) : ((r & 2) ? 2 : 1);
          }
        on(12, 0x2EE5 + which);
        break;
      }
      case 0x6A:   // the ice
        if (made) on(14, 0x36B0);
        if (entered && it.state == 2 && b && b->state == 1) on(14, 0x36B1);   // let go of (it_802C16F8), not each time it lands again
        if (entered && it.state == 2) on(14, 0x36B6);
        break;
      case 0x6C:   // Din's Fire, flying and going off
        if (entered) { gone(); on(0, it.state == 1 ? 0x1C8 : 0x6E); }
        break;
      case 0x6D: if (made) on(0, 0x166); break;
      case 0x70: if (b && b->state < 10 && it.state >= 10) ef_sync(0x40E, -1, -1, at, nullptr, nullptr); break;   // the Shadow Ball let go
      default: break;
    }
  }
  for (const replay::ItemFrame& it : now) {
    if (it.kind != 0x4F && it.kind != 0x5F && it.kind != 0x63) continue;
    bool old = false;
    for (const replay::ItemFrame& b : before) if (b.spawn == it.spawn) old = true;
    if (old) continue;
    int owner = -1;
    for (size_t i = 0; i < tracks_.size(); ++i) if (tracks_[i].present && !tracks_[i].follower && tracks_[i].port == it.owner) owner = (int)i;
    if (owner < 0) continue;
    Track& t = tracks_[(size_t)owner];
    const float at[3] = {it.x, it.y, 0.0f}, self[3] = {t.now.x, t.now.y, 0.0f};
    if (it.kind == 0x4F) ef_sync(0x503, owner, -1, at, nullptr, nullptr);
    else if (it.kind == 0x63) ef_sync(0x4D2, owner, -1, self, nullptr, nullptr);
    else if (!t.has_gfx) { ef_sync(0x483, owner, -1, at, nullptr, nullptr); t.has_gfx = true; }
  }
}

// ---------------------------------------------------------------- the shield

namespace {
// Shield states (ftCo_MS_GuardOn .. GuardReflect).
constexpr int kGuardOn = 178, kGuard = 179, kGuardSetOff = 181, kGuardReflect = 182;   // (GuardOff, 180, spawns nothing)
constexpr int kYoshi = 14;   // Yoshi's shield is his egg (ftYs_Shield), not the bubble
// ftData +8's shield joint (x11: fp->parts[x11], so past a bone the game adds, as Link's, not the joint of that number).
int shield_joint(const FighterModel& fm) { return fm.shield_joint(); }
}  // namespace

// inlineB0: the shield's size from its health and how hard the trigger is pressed.
float EffectWorld::shield_size(const Track& t, const FighterModel& fm) const {
  const float initial = common_attr(fm, 0x90, 1.0f);   // ftCommonAttributes::initial_shield_size
  const float health = std::max(0.0f, t.now.shield);
  const float n1 = (health / shield_full_) * (t.lightshield * (shield_light_ - shield_hard_) + shield_hard_);
  const float n3 = (1.0f - shield_min_) * n1 + shield_min_;
  return n3 * initial;
}

// Where a shield was struck (ftColl_80076CBC): the bubble's edge toward whoever is nearest.
void EffectWorld::shield_struck(int index, int gfx) {
  Track& t = tracks_[(size_t)index];
  FighterModel* m = model_of(t);
  const int sj = m ? shield_joint(*m) : -1;
  Mtx34 c;
  if (sj < 0 || !joint_world(t, sj, c)) return;
  float to[3] = {c.m[0][3], c.m[1][3], c.m[2][3]};
  float best = 1e30f;
  for (Track& o : tracks_) {
    if (&o == &t || !o.present) continue;
    FighterModel* om = model_of(o);
    Mtx34 w;
    if (!om || !joint_world(o, om->common_bone(kTransN), w)) continue;
    const float dx = w.m[0][3] - c.m[0][3], dy = w.m[1][3] - c.m[1][3], d = dx * dx + dy * dy;
    if (d < best) { best = d; to[0] = w.m[0][3]; to[1] = w.m[1][3]; }
  }
  float dx = to[0] - c.m[0][3], dy = to[1] - c.m[1][3];
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len > 1e-3f) { dx /= len; dy /= len; } else { dx = t.now.facing; dy = 0; }
  const float r = std::sqrt(c.m[0][0] * c.m[0][0] + c.m[1][0] * c.m[1][0] + c.m[2][0] * c.m[2][0]) * shield_size(t, *m);
  const float at[3] = {c.m[0][3] + dx * r, c.m[1][3] + dy * r, c.m[2][3]};
  ef_sync(gfx, -1, -1, at, nullptr, nullptr);
}

// The shield's effects as the guard states spawn them (ftCo_800921DC: 1047 as it goes up,
// ftCo_80092908: 1048 held, ftCo_80092F2C: 1049 struck, ftCo_80093790: 1050 a powershield; each on
// the shield joint, in the port's colour), and the light shield amount the guard states read
// from the trigger each frame (ftCo_800925A4).
void EffectWorld::step_shield(int index, bool changed, int prev_action) {
  Track& t = tracks_[(size_t)index];
  const int a = t.now.action, kind = t.now.character;
  FighterModel* m = model_of(t);
  if (!m) return;
  if (kind == kYoshi && a == 344 && changed) shield_struck(index, 0x41C);   // his egg
  if (kind == kYoshi || a < kGuardOn || a > kGuardReflect) return;
  auto pressed = [&](float fallback) {
    const float v = (t.now.trigger - trigger_deadzone_) / (1.0f - trigger_deadzone_);
    return v < 0 ? fallback : v;
  };
  // How hard the trigger is pressed (ftCo_800925A4): each frame that begins with the shield up, from the trigger of the
  // frame before (the animation step comes before the frame's own input is read), and as it goes up from the frame's own.
  const replay::FighterFrame* last = frames_ ? frames_->at(t.port, t.follower, frame_ - 1) : nullptr;
  if (!t.frozen && last && (last->action == kGuardOn || last->action == kGuard || last->action == kGuardReflect)) {
    const float v = (last->trigger - trigger_deadzone_) / (1.0f - trigger_deadzone_);
    t.lightshield_before = t.lightshield;
    if (v >= 0) t.lightshield = v;
  }
  // A hit on the shield (ftColl's shield collision: 1052 where it struck, unless a powershield):
  // GuardSetOff begins again with each. Where it struck: the bubble's edge toward the attacker.
  bool power = false, window = false;   // (window: x221C_b2)
  if (changed && a == kGuardSetOff && frames_) {
    // A powershield (Fighter::x221C_b2, GuardReflect's first frames: ftCommonData +0x2B4, 3): struck then, or in the
    // same frame as the button raised the shield. Not by a projectile.
    // Struck again while struck: as the first time (nothing in GuardSetOff ends the window).
    int up = 0;
    int32_t was = frame_ - 1;
    const replay::FighterFrame* b = frames_->at(t.port, t.follower, was);
    for (int n = 0; n < 600 && b && b->action == kGuardSetOff; ++n) b = frames_->at(t.port, t.follower, --was);
    const replay::FighterFrame* struck = was == frame_ - 1 ? &t.now : frames_->at(t.port, t.follower, was + 1);
    for (; b && b->action == kGuardReflect && up < 4; b = frames_->at(t.port, t.follower, was - up)) ++up;
    if (up) power = up <= 3;
    else power = b && struck && (b->action < kGuardOn || b->action > kGuardReflect) && struck->lr && !b->lr;
    window = power;
    for (int32_t f = frame_ - 1; f <= frame_ && power; ++f) {
      const int64_t i = (int64_t)f - frames_->first;
      if (i < 0 || (size_t)i >= frames_->items.size()) continue;
      for (const replay::ItemFrame& it : frames_->items[(size_t)i])
        if (it.kind >= 0x30 && it.kind <= 0x72 && it.owner != t.port && std::fabs(it.x - t.now.x) < 12.0f && std::fabs(it.y - t.now.y) < 24.0f) power = false;
    }
    if (power) start_colanim(index, 118, 0);   // ftColl's shield hit: its flash, with an effect of its own
  }
  if (changed && a == kGuardSetOff) shield_struck(index, power ? 0x1B : 0x41C);
  if (changed && (prev_action != a || a == kGuardSetOff)) {
    int gfx = 0;
    switch (a) {
      case kGuardOn:
        t.lightshield_before = 0;
        t.lightshield = pressed(0.0f);
        gfx = 0x417;
        break;
      case kGuard: gfx = 0x418; break;
      case kGuardSetOff:   // (ftCo_80092F2C: none on a powershield)
        if (prev_action < kGuardOn || prev_action > kGuardReflect || prev_action == 180) {   // it went up in this same frame
          t.lightshield_before = 0;
          t.lightshield = pressed(0.0f);
        }
        gfx = window ? 0 : 0x419;
        break;
      // GuardReflect is the powershield's window, not a reflection: from GuardOn it keeps
      // GuardOn's shield (ftCo_8009388C); from Guard it raises it again (ftCo_80093A50 ->
      // ftCo_800921DC). 1050 comes only when something is reflected (ftCo_80093790, below).
      case kGuardReflect:
        if (prev_action != kGuardOn) {
          t.lightshield_before = 0;
          t.lightshield = pressed(0.0f);
          gfx = 0x417;
        }
        break;
      default: break;   // GuardOff: the shield is gone with the change
    }
    const int joint = shield_joint(*m);
    if (gfx && joint >= 0) {
      ef_sync(gfx, index, joint, nullptr, nullptr, nullptr);
      t.has_gfx = true;
    }
    if (a != kGuardReflect) return;
  }
  const int64_t frames_first = frames_ ? frames_->first : 0;
  // A projectile reflected by the powershield (ftCo_80093790, its reflect callback): 1050. The
  // replay shows it as a projectile near the shield turning back (or changing hands) this frame.
  // (A laser's shows a frame later: it turns in its own update.)
  for (int late = 0; late < 2; ++late) {
    const int64_t n = (int64_t)frame_ - frames_first + late;
    if (a != kGuardReflect || !frames_ || n < 1 || (size_t)n >= frames_->items.size()) break;
    const auto& now = frames_->items[(size_t)n];
    const auto& before = frames_->items[(size_t)n - 1];
    for (const replay::ItemFrame& it : now) {
      if ((it.kind == 0x36 || it.kind == 0x37) != (late == 1)) continue;
      if (!late && it.owner == t.port && it.owner >= 0) {   // (a laser has changed hands a frame before it turns)
        bool was_theirs = false;
        for (const replay::ItemFrame& b : before) if (b.spawn == it.spawn && b.owner != it.owner) was_theirs = true;
        if (!was_theirs) continue;
      } else {
        bool turned = false;
        for (const replay::ItemFrame& b : before)
          if (b.spawn == it.spawn && std::fabs(b.vx) > 0.05f && std::fabs(it.vx) > 0.05f && (b.vx < 0) != (it.vx < 0)) turned = true;
        if (!turned) continue;
      }
      const float dx = it.x - t.now.x, dy = it.y - (t.now.y + 8.0f);
      if (dx * dx + dy * dy > 30.0f * 30.0f) continue;
      const int joint = shield_joint(*m);
      if (joint >= 0) {
        if (t.has_gfx) destroy_effects_of(index);
        ef_sync(0x41A, index, joint, nullptr, nullptr, nullptr);
        t.has_gfx = true;
      }
      return;
    }
  }
}

// efLib_SetTevKonstColor and efLib_Cb_ApplyStoredAlpha: the port's colour into the shield's
// texture TEV (its register 0, the konstant white or grey), the alpha from light shielding.
void EffectWorld::apply_shield_look(Instance& in) {
  Desc* d = desc(in.gfx);
  if (!d) return;
  const Track* t = in.parent >= 0 && (size_t)in.parent < tracks_.size() ? &tracks_[(size_t)in.parent] : nullptr;
  const int port = t ? t->port & 3 : 0;
  const uint8_t* color = shield_colors_[port];
  const bool grey = color[0] == 0x60 && color[1] == 0x60 && color[2] == 0x60;
  const uint8_t konst[3] = {(uint8_t)(grey ? 0x80 : 0xFF), (uint8_t)(grey ? 0x80 : 0xFF), (uint8_t)(grey ? 0x80 : 0xFF)};
  const float ls = t ? t->lightshield : 0.0f;
  const int alpha = (int)(shield_alpha_ + (float)(int)(ls * (255.0f - shield_alpha_)));
  HsdModel& m = *d->model;
  const int child = child_of(m, 0);
  switch (in.shield) {
    case 0x417:
      m.set_texture_tev(child, 1, konst, color, alpha);
      break;
    case 0x419: {
      int j = child;
      for (int n = 0; n < 7 && j >= 0; ++n, j = next_of(m, j)) m.set_texture_tev(j, 0, konst, color, alpha);
      break;
    }
    default:
      m.set_texture_tev(child, 0, konst, color, alpha);
      break;
  }
}

// ftCo_800C2FD8: the blade's place and direction this frame, into the trail's ring. A held Beam
// Sword's is sampled after the items' update instead (sample_item_trail).
void EffectWorld::sample_trail(Track& t) {
  if (t.trail_count == -1 || t.trail_item) return;
  FighterModel* m = posed(t);
  SwordAttrs sa;
  if (!m || !sword_attrs(*m, sa)) { t.trail_count = -1; return; }
  Mtx34 w;
  if (!joint_world(t, sa.part, w)) return;   // fp->parts[x14]: a joint of the model itself
  for (int k = 0; k < 3; ++k) { t.trail_pos[t.trail_next][k] = w.m[k][3]; t.trail_dir[t.trail_next][k] = w.m[k][0]; }
  t.trail_next = t.trail_next == 2 ? 0 : t.trail_next + 1;
  if (t.trail_count < 3) ++t.trail_count;
}

// The held Beam Sword's trail (none held: the trail stops). The state log has the blade's reach and
// place as the item left them this frame, so it is sampled after the items' update: the blade joint
// along its y axis; reach 0 to 10.03 x the blade's length (it_802852B8).
void EffectWorld::sample_item_trail(Track& t) {
  if (t.trail_count == -1 || !t.trail_item || t.frozen || !t.present) return;
  SwordSim* s = t.follower ? nullptr : held_sword(t.port);
  auto art = common_items_.find(0x0C);
  if (!s || art == common_items_.end() || !art->second.item.model || art->second.item.model->joints().size() <= 6) { t.trail_count = -1; return; }
  if (!s->blade_ok) return;
  const float e20 = art->second.item.model->joints()[6].scale[1];
  t.trail_reach[0] = 0.0f;
  t.trail_reach[1] = 10.03f * (0.3f * e20 * s->len.value * s->out.value);
  for (int k = 0; k < 3; ++k) { t.trail_pos[t.trail_next][k] = s->blade_pos[k]; t.trail_dir[t.trail_next][k] = s->blade_dir[k]; }
  t.trail_next = t.trail_next == 2 ? 0 : t.trail_next + 1;
  if (t.trail_count < 3) ++t.trail_count;
}

// ---------------------------------------------------------------- the items

// ---------------------------------------------------------------- the Beam Sword's blade

// One first seen (itSword_Logic12_Spawned, it_802855F8): its lengths as they start (in a hand
// already, as drawn out; the seek window can begin there).
EffectWorld::SwordSim& EffectWorld::sword_sim(const replay::ItemFrame& it) {
  SwordSim& s = swords_[it.spawn];
  if (s.state < 0) {
    s.state = it.state;
    s.seen = frame_ - 1;
    s.out.value = s.out.to = it.state == 2 ? 2.0f : 1.0f;
    s.glow_n = sword_glow_frames_; s.glow_to = 0; s.glow_dir = -1;
  }
  return s;
}

// The Beam Sword the fighter at `port` holds (Fighter::item, kind 12), or null.
EffectWorld::SwordSim* EffectWorld::held_sword(int port) {
  if (!frames_ || frame_ < frames_->first || (size_t)(frame_ - frames_->first) >= frames_->items.size()) return nullptr;
  for (const replay::ItemFrame& it : frames_->items[(size_t)(frame_ - frames_->first)])
    if (it.kind == 0x0C && it.state == 2 && it.owner == port) return &sword_sim(it);
  return nullptr;
}

// Each Beam Sword's item update: a state it has just gone to (PickedUp draws the blade out to
// twice its length, 0.25 a frame; Dropped, Thrown, EnteredAir and the landing put it back over 4
// frames; each steps once as it sets them), then its state's callback (itSword_UnkMotion*_Anim:
// held, the swing's length goes back over 4 frames unless the holder is in a Beam Sword swing,
// 0x78..0x7B (ftLib_80086FA8), and the glow turns when it has got where it went), each a step.
// The fighters' callbacks (picking up, dropping, throwing) come before the item's; its collision
// (the air, the landing) after.
void EffectWorld::step_swords() {
  if (swords_.empty() && common_items_.find(0x0C) == common_items_.end()) return;
  const auto& now = frames_->items[(size_t)(frame_ - frames_->first)];
  auto tick = [&](SwordSim& s) {
    s.len.tick();
    s.out.tick();
    s.glow_n += s.glow_dir;
    if ((s.glow_dir > 0 && s.glow_n > s.glow_to) || (s.glow_dir < 0 && s.glow_n < s.glow_to)) { s.glow_n = s.glow_to; s.glow_dir = 0; }
    s.glow.tick();
  };
  auto callback = [&](SwordSim& s, const replay::ItemFrame& it, int state) {
    if (state == 2) {
      // Not in a sword swing (as the items' update sees the holder): the swing's length goes back.
      for (const Track& t : tracks_)
        if (!t.follower && t.present && t.port == it.owner && !(t.items_saw_action >= 0x78 && t.items_saw_action < 0x7C)) { s.len.go(1.0f, 4.0f); break; }
      const int span = sword_glow_frames_;
      if (s.glow_dir == 0 && s.glow_n == s.glow_to) {
        if (s.glow_to == 0) {
          s.glow_n = 0; s.glow_to = span; s.glow_dir = 1;
          s.glow.value = sword_glow_[0];
          s.glow.go(sword_glow_[1], (float)span);
        } else if (s.glow_to == span) {
          s.glow_n = span; s.glow_to = 0; s.glow_dir = -1;
          s.glow.go(sword_glow_[0], (float)span);
        }
      }
    }
    tick(s);
  };
  auto enter = [&](SwordSim& s, int state) {
    s.len.go(1.0f, 4.0f);
    if (state == 2) {   // PickedUp: from 1, a quarter of the way to 2 a frame; the glow goes on
      s.out.value = 1.0f;
      s.out.go(2.0f, 4.0f);
    } else {            // Dropped, Thrown, EnteredAir, it_80285424: back to 1, the glow down
      s.out.go(1.0f, 4.0f);
      s.glow_n = sword_glow_frames_; s.glow_to = 0; s.glow_dir = -1;
      s.glow.go(sword_glow_[0], (float)sword_glow_frames_);
    }
    tick(s);
  };
  for (const replay::ItemFrame& it : now) {
    if (it.kind != 0x0C) continue;
    SwordSim* sp = &sword_sim(it);
    if (sp->seen != frame_ - 1) { swords_.erase(it.spawn); sp = &sword_sim(it); }   // seen again after a gap
    SwordSim& s = *sp;
    if (it.state != s.state) {
      if (it.state == 2 || it.state == 3) { enter(s, it.state); callback(s, it, it.state); }
      else { callback(s, it, s.state); enter(s, it.state); }
    } else {
      callback(s, it, it.state);
    }
    if (s.pend_mode == 0) { s.len.value = 1.0f; s.len.go(s.pend_to, s.pend_frames); }
    else if (s.pend_mode == 1) s.len.go(1.0f, s.pend_frames);
    s.pend_mode = -1;
    s.state = it.state;
    s.seen = frame_;
    // The blade's joint (it_80285314: the item's joint 5) after this update, held.
    s.blade_ok = false;
    if (it.state == 2) {
      HsdModel* m = pose_common_item(it);
      if (m && m->joints().size() > 5) {
        const Mtx34& w = m->joints()[5].world;
        for (int k = 0; k < 3; ++k) { s.blade_pos[k] = w.m[k][3]; s.blade_dir[k] = w.m[k][1]; }
        s.blade_ok = true;
      }
    }
  }
  for (auto i = swords_.begin(); i != swords_.end();) {
    if (i->second.seen != frame_) i = swords_.erase(i);
    else ++i;
  }
  for (Track& t : tracks_) sample_item_trail(t);
}

void EffectWorld::step_items(int32_t frame) {
  if (!frames_ || frame < frames_->first || (size_t)(frame - frames_->first) >= frames_->items.size()) return;
  const auto& now = frames_->items[(size_t)(frame - frames_->first)];
  const std::vector<replay::ItemFrame>* before = frame > frames_->first ? &frames_->items[(size_t)(frame - 1 - frames_->first)] : nullptr;
  step_swords();
  remember_hands();
  auto owner = [&](const replay::ItemFrame& it) -> int {
    const int kind = owner_kind(it.kind);
    for (size_t i = 0; i < tracks_.size(); ++i) {
      const Track& t = tracks_[i];
      if (t.follower || !t.present || t.now.character != kind) continue;
      if (it.owner < 0 || it.owner == t.port) return (int)i;
    }
    return -1;
  };
  // A new laser: the shot (it_802AE1D0: the blaster's recoil starts) and its muzzle flash
  // (it_802ADF10: efSync_Spawn 1166 at the hand, turned from the grip to the muzzle).
  for (const replay::ItemFrame& it : now) {
    if (!is_laser(it.kind)) continue;
    bool seen = false;
    if (before) for (const replay::ItemFrame& b : *before) if (b.spawn == it.spawn) { seen = true; break; }
    if (seen) continue;
    const int o = owner(it);
    if (o < 0) continue;
    Track& t = tracks_[(size_t)o];
    t.recoil = 1;
    FighterModel* m = model_of(t);
    Mtx34 hand;
    if (!m || !joint_world(t, m->common_bone(kRThumbNb), hand)) continue;
    const float muzzle_l[3] = {0, 1.2325f, 4.2636f}, grip_l[3] = {0, 1.2325f, 0.0136f};
    float muzzle[3], grip[3];
    hand.apply(muzzle_l, muzzle);
    hand.apply(grip_l, grip);
    const float angle = std::atan2(muzzle[1] - grip[1], muzzle[0] - grip[0]);
    last_made_ = -1;
    ef_sync(0x48E, -1, -1, muzzle, &angle, nullptr);
    if (last_made_ >= 0 && (size_t)last_made_ < live_.size()) live_[(size_t)last_made_].blaster_of = o;
  }
  // Toad's spores (it_802BE2E8): their cloud as each is made (efSync_Spawn 1235: generators 370
  // and 371 on the spore's joint), following the spore while it lasts.
  for (auto it = item_joints_.begin(); it != item_joints_.end();) {
    if (!item_on(frame, it->first)) ps_.kill_attached(it->second.get());
    if (it->second.use_count() <= 1 || !item_on(frame, it->first)) it = item_joints_.erase(it);
    else ++it;
  }
  for (const replay::ItemFrame& it : now) {
    const bool made = !item_joints_.count(it.spawn);
    if (made && !is_spore(it.kind)) continue;
    PsJointRef j = item_ref(it);
    if (made) {
      ps_.generator_attached(0, 0, 370, j);
      ps_.generator_attached(0, 0, 371, j);
    }
  }
  // A Bob-omb going off (it_80280B60 -> it_80272C08: efSync 1040 where it is).
  for (const replay::ItemFrame& it : now) {
    const CommonItem* ck = common_item(it.kind);
    if (!ck || ck->explode < 0 || it.state != ck->explode) continue;
    bool was = false;
    if (before) for (const replay::ItemFrame& b : *before) if (b.spawn == it.spawn && b.state == it.state) { was = true; break; }
    if (was) continue;
    const float pos[3] = {it.x, it.y, 0.0f};
    ef_sync(0x410, -1, -1, pos, nullptr, nullptr);
  }
  // A blaster gone (clear_blaster: efLib_DestroyAll on the item) takes its shots' flashes with it.
  for (size_t i = 0; i < live_.size();) {
    const int o = live_[i].blaster_of;
    bool held = false;
    if (o >= 0)
      for (const replay::ItemFrame& it : now)
        if (is_blaster(it.kind) && (size_t)o < tracks_.size() && tracks_[(size_t)o].now.character == owner_kind(it.kind) &&
            (it.owner < 0 || it.owner == tracks_[(size_t)o].port)) held = true;
    if (o >= 0 && !held) live_.erase(live_.begin() + (std::ptrdiff_t)i);
    else ++i;
  }
  // The blaster's joints (itFoxblaster_UnkMotion8_Phys: it_802AE63C, then it_802AE200).
  for (const replay::ItemFrame& it : now) {
    if (!is_blaster(it.kind)) continue;
    const int o = owner(it);
    if (o < 0) continue;
    Track& t = tracks_[(size_t)o];
    if (it.spawn != t.blaster_spawn) {   // it_802AE7B8: a new blaster's variables
      t.blaster_spawn = it.spawn;
      const int recoil = t.recoil;
      t.barrel = t.barrel_dir = 0;
      t.recoil = recoil == 1 ? 1 : 0;
    }
    t.barrel_drawn = t.barrel;
    if (t.barrel > 0 && t.barrel < 4) {
      t.barrel += t.barrel_dir;
      if (t.barrel >= 5) { t.barrel = 4; t.barrel_dir = 0; }
      else if (t.barrel <= 0) { t.barrel = 0; t.barrel_dir = 0; }
    }
    t.recoil_drawn = t.recoil;
    if (t.recoil > 0 && t.recoil < 14) { if (++t.recoil >= 14) t.recoil = 0; }
  }
}

// The hand a held item is put in this frame (it_8026AB54 at ftData +8 -> +0x10): where it was the
// frame before, as the state log has held turnips, parasols, Bob-ombs and Beam Swords; in an item
// swing (0x78..0x8F: the Beam Sword's, the bat's, the parasol's...) where it is now.
const Mtx34* EffectWorld::item_hand(Track& t) {
  FighterModel* fm = posed(t);
  const int hj = fm ? fm->item_hold_joint() : -1;
  if (hj < 0 || (size_t)hj >= fm->model().joints().size()) return nullptr;
  const bool swing = t.now.action >= 0x78 && t.now.action <= 0x8F;
  const int slot = (frame_ - 1) & 1;
  if (!swing && t.hand_frame[slot] == frame_ - 1) return &t.hand_world[slot];
  return &fm->model().joints()[(size_t)hj].world;
}

// Each frame, the hands of the fighters that can hold the match's items (Peach's own articles, the
// common items), for the next frame's.
void EffectWorld::remember_hands() {
  for (Track& t : tracks_) {
    if (t.follower || !t.present || (common_items_.empty() && t.now.character != kPeach)) continue;
    FighterModel* fm = posed(t);
    const int hj = fm ? fm->item_hold_joint() : -1;
    if (hj < 0 || (size_t)hj >= fm->model().joints().size()) continue;
    const int slot = frame_ & 1;
    t.hand_world[slot] = fm->model().joints()[(size_t)hj].world;
    t.hand_frame[slot] = frame_;
  }
}

// A Bob-omb's turn about the screen's axis while it falls (state 1, and frozen as it goes off in the
// air, state 11): the items' spin (it_80274658, its turn a frame from attrs +0xC times an ItCo common
// value), added each frame it is in the air (Item_8026A8EC -> it_80274A64). One that appears in
// the air turns at x70 (16) from a container's breaking, x6C (10) dropped in from above (from its
// first frame, the others from their second); the first time it bounces (it_8026DC24, landNum <= 1)
// x74 (8), the way set by how it goes and faces (before it has walked, always against the way it
// goes); landing ends the turn (it_80274740). `thrown` is the spin at x68 (15). Checked against the
// root of every Bob-omb in the state log.
float EffectWorld::bomb_fall_spin(const replay::ItemFrame& it, float thrown) const {
  if (!frames_) return 0.0f;
  auto item_at = [&](int32_t f) -> const replay::ItemFrame* {
    if (f < frames_->first || (size_t)(f - frames_->first) >= frames_->items.size()) return nullptr;
    for (const replay::ItemFrame& b : frames_->items[(size_t)(f - frames_->first)]) if (b.spawn == it.spawn) return &b;
    return nullptr;
  };
  // The last frame it turned: this one, or (going off) the one it went off in, after a fall.
  int32_t g = frame_;
  if (it.state == 11) {
    while (const replay::ItemFrame* b = item_at(g - 1)) { if (b->state != 11) break; --g; }
    const replay::ItemFrame* b = item_at(g - 1);
    if (!b || b->state != 1) return 0.0f;
  } else if (it.state != 1) {
    return 0.0f;
  }
  int32_t a = g;   // the fall's first frame
  while (const replay::ItemFrame* b = item_at(a - 1)) { if (b->state != 1) break; --a; }
  const replay::ItemFrame* start = item_at(a);
  if (!start) return 0.0f;
  const bool appeared = item_at(a - 1) == nullptr;
  const float per = thrown / 15.0f;
  float speed = appeared ? -per * (start->vy > 0.0f ? 16.0f : 10.0f) : 0.0f;
  float rot = 0.0f;
  bool bounced = false;
  for (int32_t h = appeared && start->vy <= 0.0f ? a : a + 1; h <= g; ++h) {
    rot += speed;
    const replay::ItemFrame* c = item_at(h);
    const replay::ItemFrame* p = item_at(h - 1);
    if (!bounced && c && p && c->state == 1 && p->state == 1 && c->vy > 0.0f && p->vy < 0.0f) {
      bool walked = false;
      for (int32_t k = a - 1; !walked; --k) { const replay::ItemFrame* q = item_at(k); if (!q) break; walked = q->state == 3; }
      float s = per * 8.0f * ((c->vx < 0.0f) == (c->facing < 0.0f) ? 1.0f : -1.0f);
      if (!walked) s *= -c->facing;
      speed = s;
      bounced = true;
    }
  }
  return rot;
}

// A common item: its state's animation (from the state's start), in its holder's hand while held
// (it_8026AB54 at ftData +8 -> +0x10), else where the replay has it, turned the way it faces and,
// thrown, turning a frame at a time against the way it flies (it_80274658).
HsdModel* EffectWorld::pose_common_item(const replay::ItemFrame& it) {
  const CommonItem* ck = common_item(it.kind);
  if (!ck || !frames_) return nullptr;
  for (Track& t : tracks_)
    if (t.present && !t.follower && t.port == it.owner)
      if (const FighterModel* fm = model_of(t)) if (!held_item_shown(*fm, *frames_, it, frame_)) return nullptr;
  auto found = common_items_.find(it.kind);
  if (found == common_items_.end() || !found->second.item.model || !item_archive_) return nullptr;
  const CharItems::Article& art = found->second;
  const Archive& a = *item_archive_;
  auto item_at = [&](int32_t f, uint32_t spawn) -> const replay::ItemFrame* {
    if (f < frames_->first || (size_t)(f - frames_->first) >= frames_->items.size()) return nullptr;
    for (const replay::ItemFrame& b : frames_->items[(size_t)(f - frames_->first)]) if (b.spawn == spawn) return &b;
    return nullptr;
  };
  HsdModel& m = *art.item.model;
  m.reset_pose();
  for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
  int age = 0;
  for (int32_t g = frame_ - 1; g >= frame_ - 600; --g) {
    const replay::ItemFrame* b = item_at(g, it.spawn);
    if (!b || b->state != it.state) break;
    ++age;
  }
  const int anim = it.state < 13 ? ck->anim[it.state] : -1;
  if (anim >= 0 && anim < 8) {
    if (art.anims[anim]) apply_anim_joint(a, art.anims[anim], (float)age, m, false);
    if (art.matanims[anim]) m.apply_texture_animation(a, art.matanims[anim], (float)age);
  }
  float scale = art.item.scale;
  // A lit Bob-omb swells and shrinks (it_8027D820, from the anim callbacks of its lit states 5, 6,
  // 8 and 10): its root's scale a step (attributes +0x1C) a frame, turning every so many frames
  // (+0x18). It is lit as state 4 goes to 5 (it_8027F8E0, inside state 4's callback): the steps
  // start the frame after.
  if (it.kind == 0x06 && art.special) {
    auto lit = [](int st) { return st == 5 || st == 6 || st == 8 || st == 10; };
    if (lit(it.state)) {
      int n = 0;
      for (int32_t g = frame_ - 1; g >= frame_ - 900; --g) {
        const replay::ItemFrame* b = item_at(g, it.spawn);
        if (!b || !lit(b->state)) break;
        ++n;
      }
      uint32_t w = 0;
      float step = 0.1f;
      int every = 5;
      if (a.u32(art.special + 0x1C, &w)) step = f32_of(w);
      if (a.u32(art.special + 0x18, &w)) every = std::max(1, (int)f32_of(w));
      int count = every, sign = 1;
      float add = 0.0f;
      for (int k = 0; k < n; ++k) {
        --count;
        add += step * (float)sign;
        if (count <= 0) { count = every; sign = -sign; }
      }
      scale += add;
    }
  }
  // The Beam Sword's blade (it_80284E30): joint 6 as long as 0.3 x its length at the start x the
  // swing's length x how far it is drawn out; joint 3 swelling with the glow while held.
  if (it.kind == 0x0C && m.joints().size() > 6) {
    auto sw = swords_.find(it.spawn);
    const float len = sw != swords_.end() ? sw->second.len.value : 1.0f;
    const float out = sw != swords_.end() ? sw->second.out.value : (it.state == 2 ? 2.0f : 1.0f);
    const float glow = sw != swords_.end() ? sw->second.glow.value : 0.0f;
    const float s6 = 0.3f * m.joints()[6].scale[1] * len * out;
    m.pose()[6].scale[1] = s6;
    float* j3 = m.pose()[3].scale;
    if (it.state == 2) { j3[0] = j3[2] = 1.5f * glow + s6; j3[1] = s6 + glow; }
    else { j3[0] = j3[2] = 1.0f; j3[1] = s6; }
  }
  const Mtx34* hand = nullptr;
  if (it.state < 32 && (ck->held >> it.state) & 1)
    for (size_t i = 0; i < tracks_.size(); ++i)
      if (!tracks_[i].follower && tracks_[i].present && it.owner == tracks_[i].port) { hand = item_hand(tracks_[i]); break; }
  if (hand) {
    const int hj = std::clamp(art.held, 0, (int)m.joints().size() - 1);
    const float sc[3] = {scale, scale, scale}, zero[3] = {0, 0, 0};
    const Mtx34 root = Mtx34::srt(sc, zero, zero);
    m.compute(root);
    m.compute_pinned(root, hj, held_at(m.joints()[(size_t)hj].world, *hand));
  } else {
    float spin = 0.0f;
    if (it.state < 32 && (ck->thrown >> it.state) & 1) {
      int32_t first = frame_;
      while (first > frame_ - 900) { const replay::ItemFrame* b = item_at(first - 1, it.spawn); if (!b || b->state >= 32 || !((ck->thrown >> b->state) & 1)) break; --first; }
      float dir = -it.facing;
      for (int32_t g = first; g <= frame_; ++g) {
        const replay::ItemFrame* b = item_at(g, it.spawn);
        if (b && std::fabs(b->vx) > 0.05f) dir = b->vx < 0.0f ? 1.0f : -1.0f;
        if (g > first) spin += art.spin * dir;
      }
    }
    // Turned the way it faces, but a Bob-omb: facing the screen from when it appears until it sets
    // off walking (turning 10 degrees a frame toward the way it will walk, state 3), then the way
    // it walks; falling, standing or going off (states 1, 0, 11) it keeps the turn it had.
    float turn = kHalfPi * it.facing;
    if (it.kind == 0x06) {
      int32_t g = frame_;
      const replay::ItemFrame* b = &it;
      while (b && (b->state == 0 || b->state == 1 || b->state == 11) && g > frame_ - 3600) b = item_at(--g, it.spawn);
      turn = 0.0f;
      if (b && b->state == 3) {
        int run = 0;
        while (const replay::ItemFrame* c = item_at(g - run - 1, it.spawn)) { if (c->state != 3) break; ++run; }
        turn = b->facing * std::min(kHalfPi, (float)run * (10.0f * kPi / 180.0f));
      } else if (b) {
        turn = kHalfPi * b->facing;
      }
      if (it.state == 1 || it.state == 11) spin = bomb_fall_spin(it, art.spin);
    }
    auto& top = m.pose()[0];
    top.pos[0] = it.x; top.pos[1] = it.y; top.pos[2] = 0;
    top.rot[1] = turn; top.rot[2] = spin;
    top.scale[0] = top.scale[1] = top.scale[2] = scale;
    m.compute();
  }
  return &m;
}

void EffectWorld::draw_items(Canvas& c, const View3D& view, bool outlined) {
  if (!frames_ || frame_ < frames_->first || (size_t)(frame_ - frames_->first) >= frames_->items.size()) return;
  const auto& now = frames_->items[(size_t)(frame_ - frames_->first)];
  auto item_at = [&](int32_t f, uint32_t spawn) -> const replay::ItemFrame* {
    if (f < frames_->first || (size_t)(f - frames_->first) >= frames_->items.size()) return nullptr;
    for (const replay::ItemFrame& b : frames_->items[(size_t)(f - frames_->first)]) if (b.spawn == spawn) return &b;
    return nullptr;
  };
  for (const replay::ItemFrame& it : now) {
    if (outlined && (common_item(it.kind) || own_article_code(it.kind))) continue;
    if (common_item(it.kind)) {
      // A Bob-omb going off (state 11) is hidden as it starts (it_80280B60: HSD_JObjSetFlagsAll
      // JOBJ_HIDDEN); only its explosion shows, while the item lives on for its hitbox.
      if (it.kind == 0x06 && it.state == 11) continue;
      if (HsdModel* m = pose_common_item(it)) {
        m->draw(c, view);
        ++items_drawn_;
      }
      continue;
    }
    // The fighters' other articles (effects_articles.cpp).
    if (!own_article_code(it.kind)) {
      const auto art = articles_.find(it.kind);
      const bool lined = art != articles_.end() && !art->second.line_joints.empty();
      if (lined != outlined) continue;
      if (HsdModel* m = pose_article(it)) {
        FighterModel* owner = nullptr;
        if (lined) for (Track& t : tracks_) if (t.present && t.port == it.owner && (owner = model_of(t)) && !owner->outlined()) owner = nullptr;
        if (owner) {   // it_8026EECC's three passes, in its owner's colours
          auto lines_only = [&](bool on) {
            for (uint8_t j : art->second.line_joints) if (j < m->joints().size()) m->joints()[j].hidden = !on;
            for (uint8_t j : art->second.body_joints) if (j < m->joints().size()) m->joints()[j].hidden = on;
          };
          m->set_diffuse(owner->flat_rgba());
          lines_only(true);
          m->set_layer(HsdModel::Layer::Outline, owner->outline_rgba());
          m->draw(c, view);
          lines_only(false);
          m->set_layer(HsdModel::Layer::Body);
          m->draw(c, view);
          lines_only(true);
          m->set_layer(HsdModel::Layer::OutlineDepth);
          m->draw(c, view);
          m->set_layer(HsdModel::Layer::Body);
          ++items_drawn_;
          continue;
        }
        m->draw(c, view);
        ++items_drawn_;
      }
      continue;
    }
    const CharItems* ci = items_of(owner_kind(it.kind));
    if (!ci) continue;
    if (is_laser(it.kind) && ci->laser.model) {
      // Item_UpdateRayAnimation: turned along its flight, stretched by its speed over its first
      // frames (11.25 a unit) up to its longest.
      int age = 1;
      while (age < 64 && item_at(frame_ - age, it.spawn)) ++age;
      const float speed = std::sqrt(it.vx * it.vx + it.vy * it.vy);
      float ray = std::min(ci->laser.ray_max, (float)age * speed / 11.25f);
      if (ray < 1e-5f) ray = 1e-3f;
      const float dir = it.vx > 0.0f ? 1.0f : -1.0f;
      HsdModel& m = *ci->laser.model;
      m.reset_pose();
      for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
      auto& top = m.pose()[0];
      top.pos[0] = it.x; top.pos[1] = it.y; top.pos[2] = 0;
      top.rot[0] = kPi + std::atan2(it.vy, dir == 1.0f ? -it.vx : it.vx);
      top.rot[1] = kHalfPi * dir;
      top.rot[2] = 0;
      top.scale[0] = top.scale[1] = ci->laser.scale;
      top.scale[2] = ray;
      m.compute();
      m.draw(c, view);
      ++items_drawn_;
      continue;
    }
    if (is_illusion(it.kind) && ci->illusion.model) {
      // The Illusion's ghost where the item is, and a second one two frames behind once Fox's
      // script asks for it (cmd_vars[2] == 2); in its last state only the second.
      HsdModel& m = *ci->illusion.model;
      auto ghost = [&](float x, float y) {
        m.reset_pose();
        for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
        auto& top = m.pose()[0];
        top.pos[0] = x; top.pos[1] = y; top.pos[2] = 0;
        top.rot[1] = kHalfPi * it.facing;
        top.scale[0] = top.scale[1] = top.scale[2] = ci->illusion.scale;
        m.compute();
        m.draw(c, view);
        ++items_drawn_;
      };
      int o = -1;
      for (size_t i = 0; i < tracks_.size(); ++i)
        if (!tracks_[i].follower && tracks_[i].present && tracks_[i].now.character == owner_kind(it.kind) && (it.owner < 0 || it.owner == tracks_[i].port)) { o = (int)i; break; }
      if (it.state != 2) ghost(it.x, it.y);
      if (it.state == 2 || (o >= 0 && tracks_[(size_t)o].cmd_vars[2] == 2)) {
        const replay::ItemFrame* back = item_at(frame_ - 2, it.spawn);
        if (!back) back = item_at(frame_ - 1, it.spawn);
        ghost(back ? back->x : it.x, back ? back->y : it.y);
      }
      continue;
    }
    if ((is_parasol(it.kind) || is_turnip(it.kind) || is_toad(it.kind)) && ci->data) {
      const CharItems::Article& art = is_parasol(it.kind) ? ci->parasol : is_turnip(it.kind) ? ci->turnip : ci->toad;
      if (!art.item.model) continue;
      int o = -1;
      for (size_t i = 0; i < tracks_.size(); ++i)
        if (!tracks_[i].follower && tracks_[i].present && tracks_[i].now.character == kPeach && (it.owner < 0 || it.owner == tracks_[i].port)) { o = (int)i; break; }
      if (o < 0) continue;
      FighterModel* fm = posed(tracks_[(size_t)o]);
      if (!fm) continue;
      const Archive& d = *ci->data;
      HsdModel& m = *art.item.model;
      m.reset_pose();
      for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
      // How long it has been in this state (0 its first frame), and whether since it was made.
      int age = 0;
      bool since_made = true;
      for (int32_t g = frame_ - 1; g >= frame_ - 600; --g) {
        const replay::ItemFrame* b = item_at(g, it.spawn);
        if (!b) break;
        if (b->state != it.state) { since_made = false; break; }
        ++age;
      }
      auto play = [&](int k, float t) {
        if (k < 0 || k > 2) return;
        if (art.anims[k]) apply_anim_joint(d, art.anims[k], t, m, false);
        if (art.matanims[k]) m.apply_texture_animation(d, art.matanims[k], t);
      };
      bool held = true;
      float spin = 0.0f;
      if (is_parasol(it.kind)) {
        // Its states (itPeachParasol's logic table, 803F74F8): 0 shut, 1 opening (its animation 0 at
        // it_802BDD40's four frames a frame), 2 closing (animation 1), as it is made from its end.
        if (it.state == 1) play(0, 4.0f * (float)(age + 1));
        else if (it.state == 2) play(1, since_made ? 1000.0f : (float)age);
      } else if (is_turnip(it.kind)) {
        // The face (it_802BD4AC's pick, item +0xDD8, shown by it_80273670: animation 0 at the face's
        // frame), which Slippi keeps in the item's second misc byte. Pulled and held (states 0 and 4: the logic
        // table at 803F74A8): animation 1 as it is pulled, from the start. Thrown, dropped and falling
        // (2, 3, 1): it flies on its own, turning 21 degrees a frame (the way it goes).
        play(0, (float)std::min<int>(it.misc[1], 7));
        held = it.state == 0 || it.state == 4;
        if (held) {
          int pulled = 0;
          for (int32_t g = frame_ - 1; g >= frame_ - 600; --g) { const replay::ItemFrame* b = item_at(g, it.spawn); if (!b || (b->state != 0 && b->state != 4)) break; ++pulled; }
          play(1, (float)pulled);
        } else {
          play(1, 1000.0f);
          int32_t first = frame_;
          while (first > frame_ - 900) { const replay::ItemFrame* b = item_at(first - 1, it.spawn); if (!b || b->state == 0 || b->state == 4) break; --first; }
          float dir = -it.facing;
          for (int32_t g = first; g <= frame_; ++g) {
            const replay::ItemFrame* b = item_at(g, it.spawn);
            if (b && std::fabs(b->vx) > 0.05f) dir = b->vx < 0.0f ? 1.0f : -1.0f;
            if (g > first) spin += 0.36651914f * dir;
          }
        }
      } else {
        // Toad (itPeachToad's logic table, 803F7528): 0 as he comes out, 1 his spores' attack.
        play(it.state == 1 ? 1 : 0, (float)age);
      }
      if (held) {
        const Mtx34* hand = item_hand(tracks_[(size_t)o]);
        if (!hand) continue;
        const int hj = std::clamp(art.held, 0, (int)m.joints().size() - 1);
        const float s[3] = {art.item.scale, art.item.scale, art.item.scale}, zero[3] = {0, 0, 0};
        const Mtx34 root = Mtx34::srt(s, zero, zero);
        m.compute(root);
        m.compute_pinned(root, hj, held_at(m.joints()[(size_t)hj].world, *hand));
      } else {
        auto& top = m.pose()[0];
        top.pos[0] = it.x; top.pos[1] = it.y; top.pos[2] = 0;
        top.rot[0] = 0; top.rot[1] = kHalfPi * it.facing; top.rot[2] = spin;
        top.scale[0] = top.scale[1] = top.scale[2] = art.item.scale;
        m.compute();
      }
      m.draw(c, view);
      ++items_drawn_;
      continue;
    }
    if (is_blaster(it.kind) && ci->blaster.model) {
      int o = -1;
      for (size_t i = 0; i < tracks_.size(); ++i)
        if (!tracks_[i].follower && tracks_[i].present && tracks_[i].now.character == owner_kind(it.kind) && (it.owner < 0 || it.owner == tracks_[i].port)) { o = (int)i; break; }
      if (o < 0) continue;
      Track& t = tracks_[(size_t)o];
      FighterModel* fm = posed(t);
      if (!fm) continue;
      const int hand = fm->common_bone(kRThumbNb);
      if (hand <= 0 || (size_t)hand >= fm->model().joints().size()) continue;
      HsdModel& m = *ci->blaster.model;
      m.reset_pose();
      for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
      // it_802AE63C and it_802AE200: the barrel and the recoil, as last applied.
      const int c1 = child_of(m, 0), c2 = child_of(m, c1), c3 = child_of(m, c2), c4 = child_of(m, c3);
      const int j1 = next_of(m, c4), j2 = next_of(m, j1), j3 = next_of(m, j2);
      auto& pose = m.pose();
      const int r = std::clamp(t.recoil_drawn, 0, 13), b = std::clamp(t.barrel_drawn, 0, 4);
      if (c4 >= 0) pose[(size_t)c4].pos[1] = kBarrelY[b];
      if (j1 >= 0) pose[(size_t)j1].pos[2] = kRecoilZ[r];
      if (j2 >= 0) pose[(size_t)j2].scale[1] = pose[(size_t)j2].scale[2] = kRecoilScale[r];
      if (j3 >= 0) pose[(size_t)j3].rot[0] = kRecoilRotX[r];
      // it_802ADDD0: put away (0 or 2) hides everything under the top joint.
      if (t.blaster_shown != 1) hide_tree(m, c1);
      // Held in the right hand (RThumbNb), as FighterModel holds its article: the held joint takes
      // the hand's place and orientation, the item's own scale kept.
      const int held = (int)ci->blaster.ray_max;
      const float s[3] = {ci->blaster.scale, ci->blaster.scale, ci->blaster.scale}, zero[3] = {0, 0, 0};
      const Mtx34 root = Mtx34::srt(s, zero, zero);
      m.compute(root);
      m.compute_pinned(root, held, held_at(m.joints()[(size_t)held].world, fm->model().joints()[(size_t)hand].world));
      m.draw(c, view);
      ++items_drawn_;
    }
  }
}

// ---------------------------------------------------------------- the sword trail

// ftCo_800C2600: the trail as a triangle strip from the ring's places, the blade's turn between them
// filled in a step every 5 degrees, coloured from the inner colour to the outer and faded from the
// newest to the oldest.
void EffectWorld::draw_trails(Canvas& c, const View3D& view) {
  struct V { float p[3]; uint8_t col[4]; };
  bool begun = false;
  for (Track& t : tracks_) {
    if (!t.present || t.trail_count <= 1) continue;
    SwordAttrs sa;
    if (t.trail_item) {
      auto art = common_items_.find(0x0C);
      if (art == common_items_.end() || !item_archive_ || !item_sword_attrs(*item_archive_, art->second.special, sa)) continue;
      sa.inner_reach = t.trail_reach[0];
      sa.outer_reach = t.trail_reach[1];
    } else {
      FighterModel* m = model_of(t);
      if (!m || !sword_attrs(*m, sa)) continue;
    }
    const float x20F8 = sa.inner_reach, x20FC = sa.outer_reach;
    const int count = t.trail_count, idx = t.trail_next;
    float cum[4] = {0, 0, 0, 0};
    float total = 0;
    {
      int dp = 1, cur = idx != 0 ? idx - 1 : 2, next = 0;
      float prev[3] = {0, 0, 0};
      for (int i = count - 1; i >= 0; --i) {
        float delta[3];
        for (int k = 0; k < 3; ++k) delta[k] = t.trail_dir[cur][k] * x20FC + t.trail_pos[cur][k] - prev[k];
        if (i != count - 1) {
          total += std::sqrt(delta[2] * delta[2] + (delta[0] * delta[0] + delta[1] * delta[1]));
          if (dp < 4) cum[dp++] = total;
        }
        std::memcpy(prev, delta, sizeof prev);
        if (i != 0) next = cur != 0 ? cur - 1 : 2;
        cur = next;
      }
    }
    if (total < 0.00001f) total = 1.0f;
    std::vector<V> v;
    v.reserve(160);
    const float diff = x20FC - x20F8;
    const float inner_b = sa.inner_k * diff + x20F8, outer_b = sa.outer_k * diff + x20F8;
    const float inner_d = x20F8 - inner_b, outer_d = x20FC - outer_b;
    const float a_span = (float)(sa.alpha_new - sa.alpha_old), a_base = (float)sa.alpha_old;
    float interp = 1.0f;
    int cur = idx != 0 ? idx - 1 : 2, next = cur, dist_i = 0;
    auto put = [&](const float dir[3], const float base[3], float s, const uint8_t rgb[3], int alpha) {
      V x;
      for (int k = 0; k < 3; ++k) x.p[k] = dir[k] * s + base[k];
      x.col[0] = rgb[0]; x.col[1] = rgb[1]; x.col[2] = rgb[2]; x.col[3] = (uint8_t)alpha;
      v.push_back(x);
    };
    for (int remaining = count - 1; remaining >= 0; --remaining) {
      const float* dir = t.trail_dir[cur];
      const float* pos = t.trail_pos[cur];
      float outer_s = interp * outer_d + outer_b, inner_s = interp * inner_d + inner_b;
      ++dist_i;
      int alpha = (int)(interp * a_span + a_base);
      put(dir, pos, inner_s, sa.inner, alpha);
      put(dir, pos, outer_s, sa.outer, alpha);
      if (remaining != 0) {
        const int nr = cur != 0 ? cur - 1 : 2;
        const float* ndir = t.trail_dir[nr];
        const float* npos = t.trail_pos[nr];
        next = nr;
        // lbVector_CrossprodNormalized (always non-null) and lbVector_Angle.
        float cross[3] = {dir[1] * ndir[2] - dir[2] * ndir[1], dir[2] * ndir[0] - dir[0] * ndir[2], dir[0] * ndir[1] - dir[1] * ndir[0]};
        const float cl = std::sqrt(cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2]);
        if (cl != 0.0f) for (float& x : cross) x /= cl;
        const float la = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]), lb = std::sqrt(ndir[0] * ndir[0] + ndir[1] * ndir[1] + ndir[2] * ndir[2]);
        float angle = 0;
        if (la * lb > 1e-10f) angle = std::acos(std::clamp((dir[0] * ndir[0] + dir[1] * ndir[1] + dir[2] * ndir[2]) / (la * lb), -1.0f, 1.0f));
        const int sub = (int)(angle / 0.0872664600610733f);
        interp = 1.0f - (dist_i < 4 ? cum[dist_i] : total) / total;
        if (sub && v.size() + 2 * (size_t)sub < 150) {
          const float frac = 1.0f / (float)(sub + 1);
          angle *= frac;
          const float in2 = frac * ((interp * inner_d + inner_b) - inner_s);
          const float out2 = frac * ((interp * outer_d + outer_b) - outer_s);
          const int a_step = (int)(frac * ((interp * a_span + a_base) - (float)alpha));
          float base[3] = {pos[0], pos[1], pos[2]};
          const float stepv[3] = {frac * (npos[0] - pos[0]), frac * (npos[1] - pos[1]), frac * (npos[2] - pos[2])};
          float cum_angle = 0;
          for (int j = 0; j < sub; ++j) {
            cum_angle += angle;
            for (int k = 0; k < 3; ++k) base[k] += stepv[k];
            inner_s += in2;
            outer_s += out2;
            alpha += a_step;
            float d[3] = {dir[0], dir[1], dir[2]};
            rotate_about_unit_axis(d, cross, cum_angle);
            put(d, base, inner_s, sa.inner, alpha);
            put(d, base, outer_s, sa.outer, alpha);
          }
        }
      }
      cur = next;
    }
    if (v.size() < 3) continue;
    if (!begun) {
      begun = true;
      c.begin_3d();
      setup_view_3d(c, view);
      const Mtx34& vm = view.view;
      const float m0[12] = {vm.m[0][0], vm.m[0][1], vm.m[0][2], vm.m[0][3], vm.m[1][0], vm.m[1][1],
                            vm.m[1][2], vm.m[1][3], vm.m[2][0], vm.m[2][1], vm.m[2][2], vm.m[2][3]};
      c.xff(0x0000, m0, 12);   // GX_PNMTX0: the camera
      c.cp(0x30, 0);
      c.xf1(0x1018, 0);
      // One colour channel from the vertex colours, no texture, one stage passing it on.
      c.xf1(0x1009, 1);
      c.xf1(0x103F, 0);
      c.xf1(0x100E, 1);
      c.xf1(0x1010, 1);
      c.xf1(0x1012, 0);
      c.bp(0x00, 0u | (1u << 4) | (0u << 10) | (0u << 14));   // no culling
      for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t swap = (i & 1) ? (2u | (3u << 2)) : (0u | (1u << 2));
        c.bp(0xF6 + i, swap | (0x0Cu << 4) | (0x1Cu << 9) | (0x0Cu << 14) | (0x1Cu << 19));
      }
      c.bp(0xC0, cenv(15, 15, 15, 10));   // GX_PASSCLR: the rasterised colour
      c.bp(0xC1, aenv(7, 7, 7, 5));
      c.bp(0x28, 7u | (7u << 3) | (0u << 7) | ((7u | (7u << 3) | (7u << 7)) << 12));
      c.bp(0x41, 1u | (1u << 3) | (5u << 5) | (4u << 8));   // blended over (src alpha, 1 - src alpha), alpha not written
      c.bp(0xF3, 0u | (0u << 8) | (4u << 16) | (4u << 19) | (0u << 22));   // alpha > 0
      c.bp(0x40, 1u | (3u << 1) | (0u << 4));   // depth tested (<=), not written
      set_fog_3d(c, nullptr, view.near_z, view.far_z);
      c.cp(0x50, (1u << 9) | (1u << 13));
      c.cp(0x60, 0);
      c.cp((uint8_t)(0x70 + kVat), 1u | (4u << 1) | (1u << 13) | (5u << 14) | (1u << 21) | (4u << 22) | (1u << 30));
      c.cp((uint8_t)(0x80 + kVat), 1u << 31);
      c.cp((uint8_t)(0x90 + kVat), 0);
    }
    // GXBegin(GX_TRIANGLESTRIP, numVerts + 1): vertex 0, vertex 2, then 1 onwards.
    const size_t n = v.size();
    std::vector<uint8_t> out;
    out.reserve(3 + (n + 1) * 16);
    out.push_back((uint8_t)(0x98 | kVat));
    out.push_back((uint8_t)((n + 1) >> 8));
    out.push_back((uint8_t)(n + 1));
    auto f = [&](float x) { uint32_t u; std::memcpy(&u, &x, 4); out.push_back((uint8_t)(u >> 24)); out.push_back((uint8_t)(u >> 16)); out.push_back((uint8_t)(u >> 8)); out.push_back((uint8_t)u); };
    auto vert = [&](const V& x) { f(x.p[0]); f(x.p[1]); f(x.p[2]); for (int k = 0; k < 4; ++k) out.push_back(x.col[k]); };
    vert(v[0]);
    vert(v[2]);
    for (size_t i = 1; i < n; ++i) vert(v[i]);
    c.raw(out.data(), out.size());
    ++trails_drawn_;
  }
  if (begun) c.end_3d();
}

}  // namespace launcher
