// Cosmetics, module materials: a fighter's costume as the things it is made of (docs/cosmetics-2026-12-22.md,
// "Materials"). Mario's overalls are four textures and a part of two more; here they are one material with one colour,
// as his vanilla costumes change them: together.
//
// Two things say what belongs together. Each texture of a fighter's first costume has a name, given by looking at it
// (material_labels.inc, from tools/cosmetics/material_labels.py). And the fighter's other vanilla costumes are compared
// with the one edited: what has the same colour in every one of them is the same thing, so a place of a texture that shows
// several things (the skin around an eye, the red behind the cap's letter) goes to the material it changes with.
//
// Plain computation on files' bytes, like skin.h. SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

#include "places.h"
#include "skin.h"

namespace cosmetics {

enum class Stuff : uint8_t { Clothes, Armor, Fur, Skin, Hair, Eyes, Mouth, Metal, Gear, Other };
const char* stuff_name(Stuff s);

struct Material {
  // One colour's share of one surface: a texture's place (places.h), else (place -1) one of the surface's main colours.
  struct Unit {
    int surface = 0;                  // its number in the part
    int place = -1, colour = -1;
    int pixels = 0;
    Rgb was;                          // as on the disc
  };
  // One colour of the material, in everything it is on: what the vanilla costumes change together.
  struct Tone {
    Rgb colour;                       // its largest unit's
    bool varies = false;              // the vanilla costumes give it other colours
    int pixels = 0;
    std::vector<Unit> units;          // the largest first
    std::vector<Rgb> vanilla;         // its colour in each vanilla costume (the one edited too)
    std::vector<bool> found;          // false: that costume hasn't the same drawing there, the colour is nothing
  };
  std::string name;
  Stuff stuff = Stuff::Other;
  bool varies = false;
  int pixels = 0;
  std::vector<Tone> tones;            // the largest first, kPlacesMax at most
};

struct Materials {
  std::vector<Material> list;         // the ones the vanilla costumes change first, then by what they are
  std::vector<std::string> names;     // each surface's own name by its label ("": it has none)
};

struct CostumeFile { const DatFile* file = nullptr; const Part* part = nullptr; };   // null: it couldn't be read
// The materials of fighter `subject`'s vanilla costume `which`. `costumes`: every vanilla costume of the fighter, in order,
// each with its Costume part (scan_costume's).
Materials materials_of(int subject, int which, const std::vector<CostumeFile>& costumes);

// A tone given a colour: what each of its units becomes (its own shade of the new colour).
Rgb unit_colour(const Material::Tone& t, const Material::Unit& u, Rgb to);

}  // namespace cosmetics
