// What a stage's own C code decides when a match starts, for every versus stage (stage_model.cpp). The
// rest is read from the player's disc: the stage's file, light group and fog group from main.dol's tables,
// and its models, animations, loop flags, lights, fog, scale and marked points from its file.
// Each row is from the decomp's gr/gr<stage>.c: the model groups its on_init makes, in order, and what
// each group's init does. A group that starts hidden and is only shown by chance or by the match (Kraid,
// Fourside's crane and UFO...) is left out: the replay has nothing that says when.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace launcher {

enum : uint8_t {
  kGroupLoop = 1,     // the stage's code runs its animation again and again (whatever the file's loop flag says)
  kGroupHold = 2,     // its animation is stopped at its first frame (rate 0)
  kGroupNoAnim = 4,   // its init starts no animation over the whole group
  kGroupNoFog = 8,    // drawn without the stage's fog (x10_flags.b2 cleared)
  kGroupTimed = 32,   // its animations change as the match goes (StageModel::plan)
  kGroupShadowCheck = 64,   // each fighter's shadow is cast only on the joints the stage's rule says (x10_flags.b5)
  kGroupMoves = 16,   // its place is worked out each frame (StageModel::place_groups)
};
// `layer`: the camera draws 2 (backgrounds), then 1, then 0, and 3 after the match (x11_flags.b012,
// Camera_800310A0).
struct StageGroupRow { int8_t stage, group, layer; uint8_t flags; };
constexpr StageGroupRow kStageGroups[] = {
    // Fountain of Dreams (2 and 4 made by 3's init)
    {2, 0, 0, 0}, {2, 1, 1, 0}, {2, 3, 1, kGroupShadowCheck}, {2, 2, 0, 0}, {2, 4, 0, kGroupLoop},
    // Pokemon Stadium (group 2 makes 5, its neutral form)
    {3, 0, 0, 0}, {3, 1, 1, kGroupLoop}, {3, 2, 1, 0}, {3, 5, 0, kGroupTimed | kGroupMoves | kGroupShadowCheck},
    // Princess Peach's Castle
    {4, 0, 0, 0}, {4, 4, 2, 0}, {4, 3, 0, kGroupShadowCheck}, {4, 6, 0, kGroupNoAnim | kGroupShadowCheck},
    // Kongo Jungle
    {5, 0, 0, 0}, {5, 10, 0, kGroupShadowCheck}, {5, 5, 0, 0}, {5, 3, 0, 0}, {5, 6, 1, 0}, {5, 4, 0, 0},
    // Brinstar
    {6, 0, 0, 0}, {6, 1, 1, 0}, {6, 6, 0, 0}, {6, 7, 0, 0}, {6, 4, 0, kGroupNoAnim}, {6, 8, 1, 0},
    // Corneria
    {7, 7, 2, kGroupNoFog}, {7, 3, 1, kGroupMoves | kGroupShadowCheck}, {7, 0, 0, kGroupMoves}, {7, 8, 1, kGroupNoAnim}, {7, 9, 1, 0}, {7, 4, 1, 0},
    // Yoshi's Story (2: Randall)
    {8, 0, 0, 0}, {8, 1, 2, 0}, {8, 3, 0, kGroupShadowCheck}, {8, 2, 0, 0},
    // Onett
    {9, 0, 0, 0}, {9, 2, 2, 0}, {9, 5, 0, kGroupShadowCheck}, {9, 4, 0, kGroupHold | kGroupShadowCheck}, {9, 3, 0, 0},
    // Mute City
    {10, 0, 0, 0}, {10, 30, 0, kGroupShadowCheck}, {10, 29, 0, kGroupShadowCheck}, {10, 2, 0, 0},
    // Rainbow Cruise (3 is also the course the others are moved along)
    {11, 3, 0, kGroupLoop | kGroupMoves}, {11, 0, 0, 0}, {11, 2, 2, kGroupMoves}, {11, 5, 0, kGroupMoves}, {11, 1, 0, kGroupMoves},
    {11, 6, 0, kGroupLoop | kGroupMoves}, {11, 4, 0, kGroupMoves},
    // Jungle Japes
    {12, 0, 0, 0}, {12, 4, 1, 0}, {12, 5, 1, 0}, {12, 6, 2, 0}, {12, 1, 1, 0}, {12, 3, 1, kGroupNoAnim}, {12, 2, 1, kGroupShadowCheck},
    // Great Bay (4: the water in front)
    {13, 0, 0, 0}, {13, 3, 1, kGroupLoop}, {13, 2, 1, kGroupShadowCheck}, {13, 1, 1, kGroupMoves | kGroupShadowCheck}, {13, 4, 3, kGroupLoop}, {13, 9, 2, kGroupHold}, {13, 5, 2, kGroupHold},
    {13, 6, 2, kGroupHold}, {13, 7, 2, kGroupHold}, {13, 8, 2, kGroupHold},
    // Hyrule Temple
    {14, 0, 0, 0}, {14, 1, 2, 0}, {14, 2, 0, kGroupShadowCheck},
    // Brinstar Depths
    {15, 0, 0, 0}, {15, 2, 2, 0}, {15, 3, 0, 0},
    // Yoshi's Island
    {16, 0, 0, 0}, {16, 1, 0, kGroupNoAnim},
    // Green Greens
    {17, 0, 0, 0}, {17, 2, 2, 0}, {17, 6, 0, kGroupNoAnim}, {17, 5, 0, 0}, {17, 4, 0, 0},
    // Fourside
    {18, 0, 0, 0}, {18, 4, 2, kGroupNoFog}, {18, 6, 1, kGroupShadowCheck}, {18, 2, 0, 0}, {18, 1, 1, kGroupHold | kGroupShadowCheck},
    // Mushroom Kingdom, Mushroom Kingdom II
    {19, 0, 0, 0}, {19, 3, 0, 0},
    {20, 0, 0, 0}, {20, 2, 0, kGroupNoAnim},
    // Venom
    {22, 4, 2, kGroupNoFog}, {22, 0, 0, 0}, {22, 5, 0, kGroupShadowCheck}, {22, 7, 0, kGroupNoFog},
    // Poke Floats (the Pokemon: kPokeFloats)
    {23, 0, 0, 0}, {23, 1, 2, 0}, {23, 4, 0, 0},
    // Big Blue (its 30 racing cars, group 33, are placed at random)
    {24, 31, 0, kGroupMoves}, {24, 0, 0, 0}, {24, 1, 2, 0}, {24, 2, 1, kGroupNoFog}, {24, 34, 0, 0}, {24, 35, 0, kGroupMoves | kGroupShadowCheck},
    // Icicle Mountain, Icetop (the climb's sections, groups 1-6, are stacked in a random order)
    {25, 0, 0, 0}, {25, 8, 2, 0},
    {26, 0, 0, 0}, {26, 8, 2, 0},
    // Flat Zone
    {27, 0, 0, 0}, {27, 1, 2, 0}, {27, 2, 0, kGroupMoves},
    // Dream Land N64, Yoshi's Island N64, Kongo Jungle N64
    {28, 0, 0, 0}, {28, 3, 2, kGroupNoFog}, {28, 7, 1, kGroupTimed}, {28, 5, 1, 0}, {28, 4, 0, kGroupShadowCheck}, {28, 6, 0, kGroupTimed}, {28, 1, 0, kGroupTimed},
    {29, 0, 0, 0}, {29, 1, 2, 0}, {29, 4, 1, kGroupShadowCheck}, {29, 5, 1, 0}, {29, 2, 1, 0},
    {30, 0, 0, 0}, {30, 3, 0, kGroupShadowCheck}, {30, 1, 0, 0},
    // Battlefield (3: what changes the background; 2 and 4: the backgrounds it changes to)
    {31, 0, 0, 0}, {31, 3, 2, 0}, {31, 1, 2, 0}, {31, 6, 0, 0}, {31, 2, 2, 0}, {31, 4, 2, 0},
    // Final Destination
    {32, 8, 2, kGroupTimed}, {32, 7, 2, kGroupTimed}, {32, 6, 2, kGroupTimed}, {32, 5, 2, kGroupTimed}, {32, 4, 2, kGroupTimed}, {32, 9, 2, kGroupTimed},
    {32, 0, 0, 0}, {32, 1, 1, 0}, {32, 2, 0, 0}, {32, 3, 1, 0},
};

// Material flags the group's init sets and clears on a joint and what is under it (grMaterial_801C8858 and
// _801C8A04): 1 << 29 writes no depth, 1 << 27 tests none.
struct StageMaterialRow { int8_t stage, group; uint8_t joint; uint32_t set, clear; };
constexpr StageMaterialRow kStageMaterials[] = {
    {7, 7, 0, 1u << 29, 1u << 27}, {8, 1, 1, 1u << 29, 0}, {19, 3, 0x2D, 1u << 29, 0}, {24, 2, 0, 1u << 29, 1u << 27},
    {27, 1, 0, 5u << 27, 0}, {28, 3, 0, 5u << 27, 0}, {29, 1, 0, 5u << 27, 0},
};

// Animations started on one joint (grAnime_801C7FF8: it and what is under it; grAnime_801C8098, `alone`:
// it only), in order, after the group's own.
struct StageAnimRow { int8_t stage, group; uint8_t joint, anim; bool alone, hold; };
constexpr StageAnimRow kStageAnims[] = {
    {8, 3, 5, 1, false, false},
    {10, 29, 6, 1, false, false},
    {11, 4, 0x01, 1, true, true}, {11, 4, 0x1A, 1, true, true}, {11, 4, 0x33, 1, true, true},
    {15, 3, 0x0D, 2, false, false},
    {16, 1, 0, 4, false, false}, {16, 1, 23, 3, false, false}, {16, 1, 26, 3, false, false},
    {20, 2, 1, 0, false, false}, {20, 2, 6, 1, false, false}, {20, 2, 5, 2, false, false},
    {22, 5, 0, 1, true, false}, {22, 5, 0x0B, 2, false, false}, {22, 5, 0x0D, 2, false, false}, {22, 5, 0x0F, 2, false, false},
    {22, 5, 4, 3, false, false}, {22, 5, 7, 3, false, false},
};

// Joints shown or hidden by the group's init, in order (`below`: with what is under them).
struct StageJointRow { int8_t stage, group; uint8_t joint; bool hidden, below; };
constexpr StageJointRow kStageJoints[] = {
    {7, 3, 5, true, false}, {7, 3, 6, false, false},
    {9, 3, 0x0B, true, true}, {9, 3, 0x01, true, true}, {9, 3, 0x06, true, true}, {9, 3, 0x10, true, true},   // the cars
    {11, 5, 0, true, true}, {11, 5, 31, false, true},
};

// Joints whose height comes from the stage's own settings (yakumono_param + `param`), or is `y`.
struct StageHeightRow { int8_t stage, group; uint8_t joint; uint16_t param; float y; };
constexpr StageHeightRow kStageHeights[] = {
    {4, 6, 1, 0x14, 0}, {4, 6, 4, 0x14, 0},
    {6, 8, 0, 0, -140.0f},   // the acid, at its lowest: it rises and falls at random
};

// Poke Floats (grPu_803E6AB0): each Pokemon's group; its place in the row is the joint of group 4 it is on.
constexpr int8_t kPokeFloats[] = {2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 13, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26};

// main.dol: the ground kind of each Slippi stage id (12 bytes each), and each kind's StageData (its
// callbacks at +4, its file's name at +8).
constexpr uint32_t kStageIdTable = 0x803E9960, kStageDataTable = 0x803DFEDC;
constexpr int kStageIds = 33, kGroundKinds = 111;

}  // namespace launcher
