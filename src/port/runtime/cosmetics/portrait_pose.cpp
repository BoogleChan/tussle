// Cosmetics, module portrait_pose (portrait_pose.h): the scenes' numbers, and each fighter's look.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "portrait_pose.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>


namespace cosmetics {
namespace {

struct PoseLamp { int8_t kind; float at[3], power[3], lights, shines, cone[5]; };
struct PoseHeld { uint8_t joints; uint16_t first; float reach; float view[12]; };
struct PosedPortrait {
  int8_t subject;
  uint8_t joints;
  uint16_t first;                     // of kPoseJoints, twelve numbers a joint
  float reach;                        // how far its joints are from the first at rest, in its armature's space
  float focal, shift_x, shift_y;
  float view[12];
  uint16_t lamp;                      // of kPoseLamps
  uint8_t lamps;
  uint16_t hold;                      // of kPoseHeld
  uint8_t holds;
};
#include "portrait_poses.inc"

const PosedPortrait* pose_of(int subject) {
  for (const PosedPortrait& p : kPosedPortraits) if (p.subject == subject) return &p;
  return nullptr;
}

// Which variant each of a fighter's parts is at when it stands in a match: the fighters' ftParts_80074A4C calls at
// their start (ftLk_Init_OnDeath and the others'). A part not named: the first part at its first, the rest at none.
std::vector<int> parts_of(int subject, int costume) {
  switch (subject) {
    case 4: case 9: case 13: case 14: case 18: case 26: return {0, 0};          // Kirby, Marth, Pikachu, Popo, Zelda, Nana
    case 6: case 21: return {0, 0, 0};                                          // Link, Young Link: sword and shield in hand
    case 23: return {0, 0, -1};                                                 // Roy
    case 12: return costume == 1 ? std::vector<int>{0, -1, 0, -1, 0, 0, -1} : std::vector<int>{0, 0, 0, -1, 0, -1, 0};   // Peach; Daisy's
    case 24: return {0, costume == 1 ? 0 : -1, costume == 2 ? 0 : -1, costume == 3 ? 0 : -1};   // Pichu's goggles, pack, scarf
    default: return {0};
  }
}

}  // namespace

bool posed_portrait_known(int subject) { return pose_of(subject) != nullptr; }

namespace {

// Each fighter's look (portrait_pose.h), as the test's "tune" measured it; one not here has the first.
struct Looks { int subject; float gain, around, contrast; };
const Looks kLooks[] = {
  {-1, 0.9f, 0.2f, 0.575f},
  {0, 0.900f, 0.200f, 0.575f},   // PlCa: 12.9 apart (12.9 with the first look)
  {1, 0.850f, 0.275f, 0.125f},   // PlDk: 12.6 apart (13.9 with the first look)
  {2, 0.950f, 0.225f, 0.725f},   // PlFx: 19.4 apart (19.7 with the first look)
  {4, 0.700f, 0.150f, 1.000f},   // PlKb: 9.7 apart (13.6 with the first look)
  {5, 1.100f, 0.200f, 0.125f},   // PlKp: 37.2 apart (38.7 with the first look)
  {6, 0.700f, 0.250f, 0.875f},   // PlLk: 19.6 apart (21.2 with the first look)
  {7, 1.075f, 0.200f, 0.500f},   // PlLg: 10.4 apart (12.0 with the first look)
  {8, 1.100f, 0.150f, 0.575f},   // PlMr: 8.3 apart (10.1 with the first look)
  {9, 0.900f, 0.225f, 0.537f},   // PlMs: 15.1 apart (15.2 with the first look)
  {10, 0.950f, 0.150f, 0.612f},   // PlMt: 17.9 apart (18.4 with the first look)
  {11, 1.300f, 0.200f, 0.575f},   // PlNs: 17.0 apart (23.5 with the first look)
  {12, 0.500f, 0.100f, 1.000f},   // PlPe: 17.4 apart (38.0 with the first look)
  {13, 0.950f, 0.375f, 0.425f},   // PlPk: 5.7 apart (8.8 with the first look)
  {14, 1.150f, 0.200f, 0.350f},   // PlPp: 12.4 apart (16.6 with the first look)
  {15, 0.900f, 0.100f, 0.725f},   // PlPr: 9.8 apart (10.6 with the first look)
  {16, 0.950f, 0.113f, 0.125f},   // PlSs: 17.1 apart (18.4 with the first look)
  {17, 0.825f, 0.150f, 0.725f},   // PlYs: 22.1 apart (22.7 with the first look)
  {18, 0.975f, 0.062f, 0.837f},   // PlZd: 26.9 apart (27.9 with the first look)
  {20, 1.100f, 0.188f, 0.500f},   // PlFc: 18.4 apart (19.8 with the first look)
  {21, 1.000f, 0.150f, 0.350f},   // PlCl: 12.7 apart (13.3 with the first look)
  {22, 0.900f, 0.150f, 0.875f},   // PlDr: 17.7 apart (18.4 with the first look)
  {23, 0.900f, 0.275f, 0.725f},   // PlFe: 14.9 apart (15.5 with the first look)
  {24, 0.825f, 0.188f, 1.000f},   // PlPc: 9.9 apart (13.3 with the first look)
  {25, 0.900f, 0.100f, 1.000f},   // PlGn: 15.1 apart (18.5 with the first look)
};
// The pictures the face parts wear in each fighter's portrait: {fighter, which of its animated textures, the frame}.
struct Faces { int subject, part, frame; };
const Faces kFaces[] = {
  {-1, 0, 0},
  {23, 0, 5},   // Roy's eyes: 10.5 apart for 21.2 with the first
  {23, 1, 5},   // 10.0 for 26.6
};
// Draws a fighter's portrait leaves out though a match shows them: {fighter, the draw}.
struct Left { int subject, draw; };
const Left kLeftOut[] = {
  {-1, 0},
};


PortraitLook look_of(int subject) {
  PortraitLook out;
  for (const Looks& k : kLooks) if (k.subject == subject) { out.gain = k.gain; out.around = k.around; out.contrast = k.contrast; }
  for (const Faces& f : kFaces) if (f.subject == subject) out.faces.push_back({f.part, f.frame});
  for (const Left& l : kLeftOut) if (l.subject == subject) out.leave_out.push_back(l.draw);
  return out;
}

}  // namespace

PortraitLook portrait_look(int subject) { return look_of(subject); }

bool portrait_scene(int subject, PortraitScene& out) {
  const PosedPortrait* p = pose_of(subject);
  if (!p) return false;
  out = PortraitScene();
  out.fighter.joints = p->joints; out.fighter.at = &kPoseJoints[(size_t)p->first * 12]; out.fighter.reach = p->reach;
  std::memcpy(out.fighter.view, p->view, sizeof p->view);
  out.focal = p->focal; out.shift_x = p->shift_x; out.shift_y = p->shift_y;
  for (size_t i = 0; i < p->lamps; ++i) {
    const PoseLamp& from = kPoseLamps[p->lamp + i];
    PortraitLamp l;
    l.kind = from.kind; l.lights = from.lights; l.shines = from.shines;
    std::memcpy(l.at, from.at, sizeof l.at); std::memcpy(l.power, from.power, sizeof l.power); std::memcpy(l.cone, from.cone, sizeof l.cone);
    out.lamps.push_back(l);
  }
  for (size_t h = 0; h < p->holds; ++h) {
    const PoseHeld& from = kPoseHeld[p->hold + h];
    PortraitPose held;
    held.joints = from.joints; held.at = &kPoseJoints[(size_t)from.first * 12]; held.reach = from.reach;
    std::memcpy(held.view, from.view, sizeof from.view);
    out.held.push_back(held);
  }
  return true;
}

std::vector<int> portrait_parts(int subject, int costume) { return parts_of(subject, costume); }

}  // namespace cosmetics
