// A skin's portrait, drawn by the launcher's own fighter model (the one the replay browser poses and draws): the fighter
// in its vanilla portrait's pose, through that portrait's camera, under its scene's lamps (runtime/cosmetics/
// portrait_pose.h: the poses, cameras and lamps of the portraits, and each fighter's measured look).
//
// It is drawn off the screen: on a canvas of its own memory, by a software GX (soft_gx.h), so it needs no renderer and
// can be made on any thread while the game runs. Three times: the fighter's own colours with no light on them, the lamps'
// light alone, and which of its materials take light; the picture is the first lit by the second where the third says,
// in light's own measure, as the scenes' own program does it.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "fighter_model.h"
#include "pictures.h"
#include "portrait_pose.h"

namespace launcher {

// 136x188, as MnSlChr's portraits (times look->size). `files`: the disc's files, a skin's colours already in the
// costume's and the fighter's own where it has any. `subject`: the fighter as cosmetics numbers them (the Ice Climbers'
// is drawn of Popo and Nana). Empty when the fighter has no pose or its files can't be read. `look`: only to measure.
cosmetics::Bitmap studio_portrait(const FighterFiles& files, int subject, int costume, const cosmetics::PortraitLook* look = nullptr);
// How many of the fighter's textures have pictures to choose from (a look's faces name one of them and a frame).
int studio_faces(const FighterFiles& files, int subject, int costume);

}  // namespace launcher
