// Cosmetics, module file_check: a costume file that isn't the disc's (a download: nucleus.h), read whole before the
// game may open it (docs/nucleus-downloads-2026-12-27.md; the design: docs/room-file-sync-2026-12-22.md, 2 and 3).
//
// The game's own loader believes its files: a pointer that leads outside the file, a list without an end or a polygon
// that names a vertex its array hasn't got would be read as they are. So every structure the game follows from a
// costume's roots is followed here first, and anything out of place refuses the file:
//   the archive: its sizes add up, every pointer the table lists is inside the data and leads inside it, and no field
//   that should be a pointer is a plain number; only a costume's roots;
//   the model: its joints (no loops, a cap on their number), each joint's meshes, materials, textures (a size and a
//   format the game draws, all their bytes there, palettes long enough), polygons (their vertex layout, their draw
//   commands whole, every vertex they name inside its array, their bones' lists ended);
//   its texture animations: each track's keys inside the file, each picture and palette it shows as a texture's.
// And, for play with others, its skeleton against the disc's costume: the same joints in the same tree. Where they
// are placed can be put right (skin.h's skeleton_of); other joints cannot.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "skin.h"

namespace cosmetics::check {

struct Costume {
  bool opens = false;                 // the game can read it
  std::string why;                    // not: what is out of place, in plain words
  int joints = 0, meshes = 0, textures = 0;
  bool same_tree = false;             // its skeleton has the disc's joints, in the same tree
  int moved = 0;                      // how many of them are placed, turned or sized differently (0: the disc's skeleton)
  // Wearable at all: it opens and has the disc's joints (the fighter's moves are made for those).
  bool wearable() const { return opens && same_tree; }
};

// `disc`: the disc's costume it stands in for (PlFxGr.dat for a PlFxGr.dat). Never throws, never reads outside `file`.
Costume costume(const DatFile& file, const DatFile& disc);
// ---- a stage skin (a whole Gr<xx>.dat with another look). The game goes on loading the disc's stage: its floor and
// walls, its spawn and camera points, its items, particles, lights, and the joints its code moves all stay the
// disc's. Only the look of a model group is taken from the file, and only where that group can stand in: read whole
// as a costume's model is, with the disc's joints in the same tree, flagged the same; placed the same where that
// matters (StageRules); and, on the stages whose code reaches meshes by number, with at least the disc's meshes and
// textures on each joint. The disc's own
// animations go on moving it; its texture animations are the file's when they have the disc's keys, else the disc's.
// What comes out is one file: the disc's, with the file's data after it and those groups pointing into it.
struct StageRules {
  int stage = -1;                     // Slippi's id, for what its own code reaches; -1: not known, the strictest
  // A match with other players: every joint must be where the disc's is, so every game agrees. Alone, only the
  // groups the stage ties to its floor and walls must be; scenery may stand elsewhere.
  bool with_others = true;
};
struct Stage {
  bool opens = false;                 // it is a stage file the check could read
  std::string why;
  int groups = 0, taken = 0;          // the disc's model groups, and how many take the file's look
  bool wearable() const { return opens && taken > 0; }
};
// `file` and `disc`: the two files whole, as on a disc. `merged`: the file the game is given, when any group is taken.
// `notes`: why each group that stays the disc's does ("part 3: a joint is placed differently").
Stage stage(const std::vector<uint8_t>& file, const std::vector<uint8_t>& disc, const StageRules& rules, std::vector<uint8_t>* merged = nullptr, std::vector<std::string>* notes = nullptr);

// Only the first half: whether the game can read it.
bool opens(const DatFile& file, std::string* why = nullptr);

}  // namespace cosmetics::check
