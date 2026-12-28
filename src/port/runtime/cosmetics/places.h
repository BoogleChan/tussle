// Cosmetics, module places: a model's texture split into the things drawn on it (docs/cosmetics-2026-12-22.md). Mario's
// eye is one picture: its skin, its white, its iris, its pupil and its eyebrow are places here, each with a colour of its
// own, though the pupil and the eyebrow are the same black.
//
// Finding them: the picture's colours (a cloth's lighter and darker shades are one), then each colour's connected pixels.
// A picture that animates (eyes closing) is one with the others: a place of one goes with the place of that colour it
// lies over in the next.
//
// Plain computation on a file's bytes, like skin.h. SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "skin.h"

namespace cosmetics {

struct PlaceMap {
  struct Sheet { int width = 0, height = 0; std::vector<uint8_t> place; };   // a picture's: each pixel's place
  struct Spot { Rgb colour; int pixels = 0; int picture = 0, x = 0, y = 0; bool detail = false; };   // its main colour, a pixel well inside it; detail: the small things of another hue drawn on another place (stitches, rivets)
  std::vector<Sheet> sheets;                            // one a picture of the surface
  std::vector<Spot> places;                             // the largest first, kPlacesMax at most
  int at(int picture, int x, int y) const;              // -1 outside
};
// A texture's places. Remembered: the same pictures are split once (any thread).
std::shared_ptr<const PlaceMap> places_of(const DatFile& f, const Surface& s);
// Each place's colour by a skin: its own, else what `colours` (edit_for's) makes of the disc's.
std::vector<Rgb> place_colours(const PlaceMap& m, const std::vector<Place>* places, const std::vector<Change>* colours);
// The surface's bytes with some places in colours of their own, over `colours`. False: not a texture that can (nothing written).
bool place_bytes(const DatFile& f, const Surface& s, const std::vector<Change>* colours, const std::vector<Place>& places, std::vector<Write>& out);

}  // namespace cosmetics
