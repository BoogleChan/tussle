// The effects the characters' special moves make from their code rather than their scripts (the
// decomp's ft/kinds/*/ft*special*.c: every efSync_Spawn and efAsync_Spawn there), as one table for
// the whole cast: who, in which states, what sets it off, which effect, where. The states between
// which a change keeps a fighter's effects (Ft_MF_KeepGfx) are the second table. Fox's and Falco's
// (their blaster goes with it) and Marth's and Roy's are in effects_fighters.cpp.
// Not here: Kirby's copied specials, and what the replay cannot tell (the shield egg's shards).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace launcher {

struct SpecialEffect {
  enum When : uint8_t {
    Enter,      // as one of the states begins (its _Enter function, or the accessory callback it sets)
    Next,       // the frame after (its first _Anim)
    Var,        // its script set command variable `index` to `value` (0: anything); taken
    Throw,      // its script set throw flag b0 (index 0) or b1 (index 1); taken
    Every,      // each frame from the one after it began
    EveryN,     // each time so many frames have passed: the integer at `value` of its special attributes
  };
  enum Flags : uint16_t {
    Common = 1,     // `part` is a Fighter_Part (ftParts_GetBoneIndex); else a joint as the fighter numbers it
    Free = 2,       // only while the fighter has no effects of its own up (Fighter::x2219_b0)
    Sets = 4,       // and it has from now on: a change of state takes them away
    Pause = 8,      // still while the fighter is in hitlag (Fighter_SetEffectHitlagCallbacks)
    AtJoint = 16,   // at the joint's place, not on it
    AtSelf = 32,    // at the fighter's position
    Facing = 64,    // its number is the way the fighter faces
    Fresh = 128,    // the effects up go first (ftCommon_8007DB24)
    Toggle = 256,   // with effects up it takes them away instead
    Keep = 512,     // the command variable is left as it is
    Later = 4096,   // Var: the frame after the script sets it
    EggSize = 1024, // its number is ftCommonAttributes +0xBC (the size of an egg's shards)
    Flat = 2048,    // its last number is the floor's slope (level: the replay does not have it)
  };
  int8_t kind, kind2;       // internal characters (-1 none)
  int16_t state[4];         // -1 none
  When when;
  uint8_t index;
  uint16_t value;
  uint16_t gfx;
  int16_t part, part2;      // the second for the two-part ones, -1 none
  uint16_t flags;
  float spread;             // moved about by up to this in x and y
};

constexpr SpecialEffect kSpecialEffects[] = {
    // Mario, Dr. Mario: the Tornado; Mario's fireball leaving his hand.
    {0, 21, {349, 350, -1, -1}, SpecialEffect::Enter, 0, 0, 0x47C, 0, -1, SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {0, -1, {343, 344, -1, -1}, SpecialEffect::Throw, 0, 0, 0x47A, 23, -1, SpecialEffect::Common | SpecialEffect::Facing, 0},
    // Luigi: the Cyclone, the fireball, the Green Missile's launch (and its misfire).
    {17, -1, {357, 358, -1, -1}, SpecialEffect::Enter, 0, 0, 0x509, 0, -1, SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {17, -1, {341, 342, -1, -1}, SpecialEffect::Throw, 0, 0, 0x507, 23, -1, SpecialEffect::Common | SpecialEffect::Facing, 0},
    {17, -1, {347, 348, 353, 354}, SpecialEffect::Enter, 0, 0, 0x50A, 4, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // Captain Falcon, Ganondorf: the Punch, the Raptor Boost's start and strike, the Kick.
    {2, -1, {347, 348, -1, -1}, SpecialEffect::Throw, 1, 0, 0x48F, 0, 57, SpecialEffect::Toggle | SpecialEffect::Sets, 0},
    {25, -1, {347, 348, -1, -1}, SpecialEffect::Throw, 1, 0, 0x50B, 0, 78, SpecialEffect::Toggle | SpecialEffect::Sets, 0},
    {2, -1, {349, 351, -1, -1}, SpecialEffect::Enter, 0, 0, 0x491, 34, -1, SpecialEffect::Pause, 0},
    {25, -1, {349, 351, -1, -1}, SpecialEffect::Enter, 0, 0, 0x50D, 25, -1, SpecialEffect::Pause, 0},
    {2, -1, {350, -1, -1, -1}, SpecialEffect::Next, 0, 0, 0x492, 1, -1, SpecialEffect::Pause | SpecialEffect::Facing, 0},
    {2, -1, {352, -1, -1, -1}, SpecialEffect::Next, 0, 0, 0x493, 1, -1, SpecialEffect::Pause | SpecialEffect::Facing, 0},
    {25, -1, {350, -1, -1, -1}, SpecialEffect::Next, 0, 0, 0x50E, 1, -1, SpecialEffect::Pause | SpecialEffect::Facing, 0},
    {25, -1, {352, -1, -1, -1}, SpecialEffect::Next, 0, 0, 0x50F, 1, -1, SpecialEffect::Pause | SpecialEffect::Facing, 0},
    {2, -1, {357, -1, -1, -1}, SpecialEffect::Throw, 1, 0, 0x490, 14, -1, SpecialEffect::Common | SpecialEffect::Toggle | SpecialEffect::Sets, 0},
    {2, -1, {359, -1, -1, -1}, SpecialEffect::Throw, 1, 0x70, 0x490, 9, -1, SpecialEffect::Common | SpecialEffect::Toggle | SpecialEffect::Sets, 0},
    {25, -1, {357, -1, -1, -1}, SpecialEffect::Throw, 1, 0, 0x50C, 14, -1, SpecialEffect::Common | SpecialEffect::Toggle | SpecialEffect::Sets, 0},
    {25, -1, {359, -1, -1, -1}, SpecialEffect::Throw, 1, 0x70, 0x50C, 9, -1, SpecialEffect::Common | SpecialEffect::Toggle | SpecialEffect::Sets, 0},
    // Donkey Kong: the Spinning Kong, the Hand Slap, the Headbutt, the Giant Punch.
    {3, -1, {381, 382, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4CA, 0, -1, 0, 0},
    {3, -1, {384, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4CC, 0, -1, SpecialEffect::AtJoint | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {3, -1, {379, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4C6, 1, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {3, -1, {380, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4C7, 1, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {3, -1, {372, 373, -1, -1}, SpecialEffect::Var, 0, 0, 0x4C8, 0, -1, SpecialEffect::Facing, 0},
    {3, -1, {377, 378, -1, -1}, SpecialEffect::Var, 0, 0, 0x4C9, 0, -1, SpecialEffect::Facing, 0},
    // Kirby: the Final Cutter, the Stone (in and out), the Inhale, the Hammer.
    {4, -1, {385, 389, -1, -1}, SpecialEffect::Enter, 0, 0, 0x494, 44, 1, SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {4, -1, {393, 396, -1, -1}, SpecialEffect::Enter, 0, 0, 0x49B, 3, -1, 0, 0},
    {4, -1, {395, 398, -1, -1}, SpecialEffect::Enter, 0, 0, 0x49C, 3, -1, 0, 0},
    {4, -1, {353, 371, -1, -1}, SpecialEffect::Var, 0, 0, 0x49A, 3, -1, SpecialEffect::Sets | SpecialEffect::Pause | SpecialEffect::Facing, 0},
    {4, -1, {383, -1, -1, -1}, SpecialEffect::Var, 0, 1, 0x496, 4, -1, SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {4, -1, {384, -1, -1, -1}, SpecialEffect::Var, 0, 1, 0x497, 4, -1, SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // Bowser: the Whirling Fortress, the Bomb's fall and landing.
    {5, -1, {359, 360, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4DA, 0, -1, SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {5, -1, {363, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4D8, -1, -1, SpecialEffect::AtSelf | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {5, -1, {362, -1, -1, -1}, SpecialEffect::Var, 0, 0, 0x4DF, 0, -1, SpecialEffect::Keep | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // Link, Young Link: the Spin Attack, on the ground and in the air.
    {6, -1, {356, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4BB, 1, 24, SpecialEffect::Common | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {6, -1, {357, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4BC, 1, 24, SpecialEffect::Common | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {20, -1, {356, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4BB, 1, 26, SpecialEffect::Common | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {20, -1, {357, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4BC, 1, 26, SpecialEffect::Common | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // Sheik: the Vanish (gone, back), the Transform (into Zelda, and as she arrives).
    {7, -1, {356, 359, -1, -1}, SpecialEffect::Enter, 0, 0, 0x504, 4, -1, SpecialEffect::AtJoint | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {7, -1, {357, 360, -1, -1}, SpecialEffect::Enter, 0, 0, 0x505, 4, -1, SpecialEffect::AtJoint | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {7, -1, {361, 363, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4FC, 43, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {7, -1, {362, 364, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4FD, 4, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // Ness: PK Thunder held, and himself as one; the PSI Magnet up, and up again after it absorbs.
    {8, -1, {359, 363, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4EE, 4, -1, SpecialEffect::Fresh | SpecialEffect::Sets, 0},
    {8, -1, {361, 365, -1, -1}, SpecialEffect::Next, 0, 0, 0x4EF, 4, -1, SpecialEffect::Fresh | SpecialEffect::Sets, 0},
    {8, -1, {368, 373, 371, 376}, SpecialEffect::Enter, 0, 0, 0x4F0, 23, -1, SpecialEffect::Fresh | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // The Ice Climbers: the Blizzard's breath.
    {10, 11, {357, 358, -1, -1}, SpecialEffect::Var, 0, 1, 0x4EC, 29, -1, 0, 0},
    // Pikachu, Pichu: the Skull Bash held and let go, the Quick Attack's trail (Pikachu's only), the
    // bolt called and landing on it.
    {12, 23, {344, 349, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4BE, 4, -1, SpecialEffect::Common | SpecialEffect::Fresh | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {12, 23, {347, 352, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4BF, 4, -1, SpecialEffect::Common | SpecialEffect::Fresh | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {12, -1, {354, -1, -1, -1}, SpecialEffect::Every, 0, 0, 0x3F4, 2, -1, SpecialEffect::Common | SpecialEffect::AtJoint | SpecialEffect::Sets | SpecialEffect::Pause, 3},
    {12, -1, {357, -1, -1, -1}, SpecialEffect::Every, 0, 0, 0x3F4, 2, -1, SpecialEffect::Common | SpecialEffect::AtJoint | SpecialEffect::Sets | SpecialEffect::Pause, 5},
    {12, -1, {355, 358, -1, -1}, SpecialEffect::Enter, 0, 0, 0x3F4, 2, -1, SpecialEffect::Common | SpecialEffect::AtJoint | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {12, 23, {359, 360, 363, 364}, SpecialEffect::Throw, 0, 0, 0x4C3, -1, -1, SpecialEffect::AtSelf, 0},
    {12, 23, {361, 365, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4C0, 0, -1, 0, 0},
    // Samus: the Screw Attack, the Charge Shot leaving the cannon.
    {13, -1, {353, 354, -1, -1}, SpecialEffect::Enter, 0, 0, 0x482, 3, -1, SpecialEffect::Pause, 0},
    {13, -1, {346, 348, -1, -1}, SpecialEffect::Var, 1, 1, 0x486, 51, -1, SpecialEffect::AtJoint | SpecialEffect::Facing, 0},
    // Yoshi: the Egg Roll's dust turning about, the egg breaking as it ends.
    {14, -1, {358, -1, -1, -1}, SpecialEffect::EveryN, 0, 0xA4, 0x3FF, -1, -1, SpecialEffect::AtSelf | SpecialEffect::Facing | SpecialEffect::Flat, 0},
    {14, -1, {359, 363, -1, -1}, SpecialEffect::Var, 0, 2, 0x4CF, 4, -1, SpecialEffect::AtJoint | SpecialEffect::EggSize | SpecialEffect::Later, 0},
    // Jigglypuff: Sing's notes, the Rollout's dust turning about and as it lands.
    {15, -1, {365, 366, 367, 368}, SpecialEffect::Enter, 0, 0, 0x4D6, 5, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {15, -1, {351, -1, -1, -1}, SpecialEffect::EveryN, 0, 0x70, 0x3FF, -1, -1, SpecialEffect::AtSelf | SpecialEffect::Facing | SpecialEffect::Flat, 0},
    // Mewtwo: the Teleport.
    {16, -1, {353, 356, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4E8, 5, -1, SpecialEffect::AtJoint | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    // Zelda: Nayru's Love, Farore's Wind (gone, back), the Transform, Din's Fire.
    {19, -1, {341, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4F4, 1, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {342, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4F5, 1, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {349, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4F6, 0, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {352, -1, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4F7, 0, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {351, 354, -1, -1}, SpecialEffect::Enter, 0, 0, 0x505, 4, -1, SpecialEffect::AtJoint | SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {355, 357, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4FC, 104, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {356, 358, -1, -1}, SpecialEffect::Enter, 0, 0, 0x4FD, 4, -1, SpecialEffect::Free | SpecialEffect::Sets | SpecialEffect::Pause, 0},
    {19, -1, {343, 344, 346, 347}, SpecialEffect::Var, 0, 1, 0x4FB, 76, -1, 0, 0},
};

// States (each -1 none) a change between keeps the effects (Ft_MF_KeepGfx).
struct KeptStates { int8_t kind, kind2; int16_t state[8]; };
constexpr KeptStates kKeptStates[] = {
    {0, 21, {349, 350, -1, -1, -1, -1, -1, -1}},
    {17, -1, {357, 358, -1, -1, -1, -1, -1, -1}},
    {17, -1, {347, 353, -1, -1, -1, -1, -1, -1}},
    {17, -1, {348, 354, -1, -1, -1, -1, -1, -1}},
    {2, 25, {347, 348, -1, -1, -1, -1, -1, -1}},
    {2, 25, {349, 351, -1, -1, -1, -1, -1, -1}},
    {2, 25, {350, 352, -1, -1, -1, -1, -1, -1}},
    {2, 25, {353, 354, 355, 356, -1, -1, -1, -1}},
    {3, -1, {381, 382, -1, -1, -1, -1, -1, -1}},
    {4, -1, {385, 386, 387, 388, 389, 390, 391, 392}},
    {4, -1, {393, 394, 395, 396, 397, 398, -1, -1}},
    {4, -1, {383, 384, -1, -1, -1, -1, -1, -1}},
    {4, -1, {353, 354, 356, 357, 371, 372, 374, 375}},
    {5, -1, {359, 360, -1, -1, -1, -1, -1, -1}},
    {6, 20, {356, 357, -1, -1, -1, -1, -1, -1}},
    {7, -1, {355, 358, -1, -1, -1, -1, -1, -1}},
    {7, -1, {356, 359, -1, -1, -1, -1, -1, -1}},
    {7, -1, {357, 360, -1, -1, -1, -1, -1, -1}},
    {7, -1, {361, 363, -1, -1, -1, -1, -1, -1}},
    {7, -1, {362, 364, -1, -1, -1, -1, -1, -1}},
    {8, -1, {359, 363, -1, -1, -1, -1, -1, -1}},
    {8, -1, {361, 365, 366, -1, -1, -1, -1, -1}},
    {8, -1, {368, 369, 371, 373, 374, 376, -1, -1}},
    {10, 11, {357, 358, -1, -1, -1, -1, -1, -1}},
    {12, 23, {344, 349, -1, -1, -1, -1, -1, -1}},
    {12, 23, {345, 347, 350, 352, -1, -1, -1, -1}},
    {12, 23, {353, 354, 355, 356, 357, 358, -1, -1}},
    {13, -1, {353, 354, -1, -1, -1, -1, -1, -1}},
    {13, -1, {349, 351, -1, -1, -1, -1, -1, -1}},
    {13, -1, {350, 352, -1, -1, -1, -1, -1, -1}},
    {14, -1, {356, 357, 358, 359, 360, 361, 362, 363}},
    {15, -1, {365, 366, 367, 368, -1, -1, -1, -1}},
    {15, -1, {369, 370, 371, 372, -1, -1, -1, -1}},
    {16, -1, {353, 356, -1, -1, -1, -1, -1, -1}},
    {16, -1, {354, 357, -1, -1, -1, -1, -1, -1}},
    {16, -1, {355, 358, -1, -1, -1, -1, -1, -1}},
    {19, -1, {341, 342, -1, -1, -1, -1, -1, -1}},
    {19, -1, {349, 352, -1, -1, -1, -1, -1, -1}},
    {19, -1, {350, 353, -1, -1, -1, -1, -1, -1}},
    {19, -1, {351, 354, -1, -1, -1, -1, -1, -1}},
    {19, -1, {355, 357, -1, -1, -1, -1, -1, -1}},
    {19, -1, {356, 358, -1, -1, -1, -1, -1, -1}},
};

}  // namespace launcher
