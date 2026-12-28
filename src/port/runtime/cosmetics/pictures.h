// Cosmetics, module pictures: the stock icon and the character select's portrait that go with a skin
// (docs/cosmetics-2026-12-22.md).
//
// They are pictures of the fighter, not of its model, so nothing on the disc says which of their pixels is the hat. A
// picture is split into parts here: its pixels by colour (a cloth's lighter and darker shades are one), then each colour
// by the places it is in. A part takes the colour of the skin's own it is most like, until the player says otherwise:
// another of the skin's colours, or one of their own.
//
// Plain computation on a file's bytes, like skin.h. SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "materials.h"
#include "skin.h"

namespace cosmetics {

enum class Which : uint8_t { Stock, Portrait };
const char* picture_file(Which w);                      // "IfAll", "MnSlChr": without its ending

struct Bitmap {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;
  explicit operator bool() const { return !rgba.empty(); }
};
// A character's (external id; 26 Nana, who has Popo's; Sheik has her own icon and Zelda's portrait) in a costume.
Bitmap read_bitmap(const DatFile& f, Which w, int character, int costume);

struct PicturePart {
  Rgb colour;                                           // its main colour
  int pixels = 0;
  int x = 0, y = 0;                                     // a pixel well inside it: what a saved colour names it by
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;                   // the box around it
  std::string material;                                 // a labelled picture's: the material it is the picture of ("": not known)
};
struct PictureMap {
  Bitmap bitmap;
  std::vector<uint8_t> part;                            // each pixel's, 255: none (clear, or the outline)
  std::vector<PicturePart> parts;                       // the largest first
};
PictureMap split(Bitmap b, Which w);
// The same for a fighter's own picture. A stock icon or portrait whose pixels are labelled (icon_labels.inc,
// portrait_labels.inc, made by tools/cosmetics/icon_labels.py) is split by what each pixel shows instead: a part is one
// colour of one material.
PictureMap split(Bitmap b, Which w, int character, int costume);

// A colour of the skin: the disc's, and what the skin makes of it. `weight`: how much of the model it covers.
struct SkinColour {
  Rgb from, to;
  double weight = 0;
  // One of a material's (tone_colours): the material's name, and the colour in each of the fighter's vanilla costumes.
  std::string material;
  bool varies = false;
  std::vector<Rgb> vanilla;
  std::vector<bool> found;
};
// Every colour of a costume by the skin, edited or not, alike ones joined. `parts`: scan_costume's (and, for Mr. Game &
// Watch, scan_fighter's own).
std::vector<SkinColour> skin_colours(const DatFile& f, const std::vector<Part>& parts, const Skin& skin);

// The costume's materials as the skin's colours (materials.h): one a colour of a material, as the editor lists them,
// the far model's left out (it shows what the others do). `part`: the Costume part the materials were made of.
std::vector<SkinColour> tone_colours(const DatFile& f, const Part& part, const Materials& ms, const Skin& skin);

// A fighter's picture in each of its vanilla costumes. What a part of one is in the others says what it shows: the red
// of Mario's icon that is brown in the costume whose cap is brown is his cap, not his shirt.
struct Vanilla {
  int subject = -1, which = 0;                          // the character, and the costume worked on
  std::vector<Bitmap> pictures;
};
Vanilla read_vanilla(const DatFile& f, Which w, int character, int costume);

// What a part's colour comes from, and what it becomes.
struct PartLook {
  enum From : uint8_t { None, Matched, Picked, Own } from = None;   // None: nothing in the skin is like it: as on the disc
  int match = -1;                                       // which of skin_colours'
  Rgb to;
};
// A part with a material (a labelled picture's) takes that material's colour among tone_colours' ones; `vanilla` then
// helps choose which of the material's colours: the one the part is like in the other costumes too.
std::vector<PartLook> looks(const PictureMap& m, Which w, const Skin& skin, const std::vector<SkinColour>& colours, const Vanilla* vanilla = nullptr);
Bitmap paint(const PictureMap& m, const std::vector<PartLook>& looks);
bool changes(const PictureMap& m, const std::vector<PartLook>& looks);
// The saved colour of the part at a pixel, if it has one.
const PartColour* part_colour(const PictureMap& m, Which w, const Skin& skin, int part);
void set_part_colour(const PictureMap& m, Which w, Skin& skin, int part, const PartColour* c);   // null: matched again

// Texels the console draws without a palette (GX_TF_RGB5A3), big-endian, in its 4x4 tiles.
constexpr uint32_t kDirectFormat = 5;
std::vector<uint8_t> direct_texels(const Bitmap& b);

}  // namespace cosmetics
