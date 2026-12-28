// Cosmetics, module portrait_pose: the vanilla character select portraits' poses, cameras and lamps, for a skin's portrait
// drawn from its own model (docs/cosmetics-2026-12-22.md, "Portraits posed from the model"): the skin itself, posed, so
// nothing is guessed from the disc's picture. The launcher's fighter model draws it (app/launcher/portrait_studio.h);
// here is what it is drawn from.
//
// The poses: portrait_poses.inc, made by tools/cosmetics/csp_poses.py from AeonSSB's Melee CSProject.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <utility>
#include <vector>

namespace cosmetics {

// Whether the fighter (26: Nana) has a pose.
bool posed_portrait_known(int subject);

// How a scene's lamps come out as a vanilla portrait's colours: the lamps' strength, the light from everywhere and the
// contrast of the result; and which picture each face part wears (eyes, a mouth: one of the fighter's animated textures,
// in the order its file lists them, and a frame of it), a part not named wearing its first. Each fighter has its own,
// measured against the disc's portrait (tests/cosmetics/portrait_studio_test.cpp, "tune"); a caller gives one only to
// measure.
struct PortraitLook {
  float gain = 0.9f, around = 0.2f, contrast = 0.575f;
  float exposure = -0.25f;            // stops, as the scenes have it
  std::vector<std::pair<int, int>> faces;   // {which of the animated textures, its frame}
  std::vector<int> leave_out;         // draws of the model the portrait doesn't show, beyond those a match doesn't
  int size = 1;                       // times 136x188, to look closely (2 at most)
};
// A fighter's own look, as measured.
PortraitLook portrait_look(int subject);

// A fighter's portrait as its scene has it (portrait_poses.inc).
struct PortraitLamp { int kind = 0; float at[3] = {0, 0, 0}, power[3] = {0, 0, 0}, lights = 1, shines = 1, cone[5] = {0, 0, 0, 0, 0}; };   // as the tool writes them
struct PortraitPose { int joints = 0; const float* at = nullptr; float reach = 0; float view[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; };
struct PortraitScene {
  PortraitPose fighter;
  float focal = 2, shift_x = 0, shift_y = 0;
  std::vector<PortraitLamp> lamps;
  std::vector<PortraitPose> held;     // what it holds: the fighter's article with as many joints
};
bool portrait_scene(int subject, PortraitScene& out);
// Which variant each of the fighter's parts shows in its portrait (-1 none).
std::vector<int> portrait_parts(int subject, int costume);

}  // namespace cosmetics
