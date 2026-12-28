// Melee's colour animations (lb_013B.c's ColorOverlay interpreter and lbcommand.c's generic
// commands): small scripts that tint a fighter (the white flash of a hit, a fire hit's orange flicker,
// invincibility's blink, a rim light), spawn effects on it as they go (a fire hit's flames), and,
// from LbBf.dat's table, flash the whole picture (lb_0219.c: a hard hit's white flash).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>

#include "menu_art.h"

namespace launcher {

// A table of colour animations (Fighter_804D653C_t: a script, its priority, a flag), in an archive.
struct ColAnimTable {
  const Archive* archive = nullptr;
  uint32_t table = 0;   // archive offset of entry 0
  int count = 0;
  bool loaded() const { return archive && table; }
  bool entry(int index, uint32_t* script, uint8_t* priority, uint8_t* flag) const;
};

class ColAnim {
public:
  // A command of the table's owner (opcode 0x15 and up: a fighter's effect, sound, ...): `at` is
  // the command's first word; returns how many words it takes.
  using Extra = std::function<int(int opcode, uint32_t at)>;
  // Command 9 (lbBgFlash_80021C48): the picture's flash `kind` with frame count `frames`.
  using Flash = std::function<void(int kind, int frames)>;

  // lb_80014498: nothing playing.
  void clear();
  // lb_800144C8: plays entry `index` of `table` if its priority is at least the playing one's;
  // `frames` > 0 stops it after that many frames.
  bool start(const ColAnimTable& table, int index, int frames = 0);
  // A script that is in no table (grMaterial_801C9604: a stage's own, from its yakumono_param), at
  // `script` in the archive step() is then given.
  void start_script(uint32_t script);
  // lb_80014258: one frame. True when the script has ended (the caller then clears it).
  bool step(const ColAnimTable& table, const Extra& extra, const Flash& flash = nullptr);

  int index() const { return index_; }
  bool playing() const { return ptr_ != 0; }
  // What it shows: a colour mixed over the model by its alpha; a light (the rim light: lighting
  // the alpha only when light_alpha, otherwise one more diffuse light) turned by rot_x / rot_yz
  // degrees.
  bool color_on = false, light_on = false, light_alpha = false;
  uint8_t color[4] = {}, light[4] = {};
  float light_rot_x = 0, light_rot_yz = 0;

private:
  uint32_t ptr_ = 0;
  int32_t timer_ = 0, frames_ = 0;
  int index_ = 0;
  int loops_ = 0;
  uint32_t stack_[8] = {};
  float c_[4] = {}, cblend_[4] = {}, l_[4] = {}, lblend_[4] = {};
};

}  // namespace launcher
