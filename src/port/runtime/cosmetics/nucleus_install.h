// Cosmetics, module nucleus_install: what happens to a file once it has arrived from SSBM Nucleus and been kept
// (downloads.h): it is checked (file_check.h) and, a costume the fighter can wear, becomes an added costume: a skin
// made on that file (Skin::source) in the fighter's first free slot, saved and in use. What the check found is said in
// plain lines, the ones the page shows (docs/nucleus-downloads-2026-12-27.md, the mockup's words).
// No network here; the disc's files come through `disc`. Any thread.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "nucleus.h"
#include "skin.h"

namespace cosmetics::nucleus {

struct Line {
  enum Tone { Plain, Good, Note, Bad } tone = Plain;
  std::string text;
};
struct Installed {
  bool worn = false;                  // it is an added costume now
  bool wearable = false;              // the check let it through (it may still have found no free slot)
  std::vector<Line> lines;
  Skin skin;                          // worn: the one made
};
using DiscFile = std::function<bool(const char* name, std::vector<uint8_t>& out)>;

const char* fighter_name(int subject);                   // "Captain Falcon"; "" for none
// The check alone, on a file that is on this PC: what the page shows for something downloaded before.
Installed look(const Card& card, const DiscFile& disc);
// The check, and the costume made when it passes. A costume already made on this file is found, not made twice.
Installed install(const Card& card, const DiscFile& disc);

}  // namespace cosmetics::nucleus
