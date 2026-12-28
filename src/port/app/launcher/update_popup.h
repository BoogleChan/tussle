// "UPDATING" while a new release is downloaded (online/updater.h): a small window at the bottom right of every launcher
// page, opening and closing as the clip buttons' "Saved" notice does (gx_osd.cpp, show_notice). In it, the corner of
// Melee's own "Challenger Approaching" screen with the sign (NtAppro, gm/gmapproach.c), on that screen's own frames.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "canvas.h"
#include "hsd_model.h"

namespace launcher {

class UpdatePopup {
public:
  // The screen's model from the player's disc into the canvas's memory. False: nothing is ever drawn.
  bool load(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file);
  // Over the page, once a frame. `on`: the download runs (it stays open at least as long as the clip notice).
  void draw(Canvas& c, bool on, double now);

private:
  void pose(float frame);
  Archive archive_;
  HsdModel model_;
  uint32_t anim_ = 0, mat_ = 0;
  Texture word_;
  float word_w_ = 0;                 // of its picture's width, the letters'
  View3D view_;
  std::vector<Light3D> lights_;
  Fog3D fog_;
  bool ready_ = false;
  float open_ = 0;                   // 0 closed, 1 open
  double last_ = 0, since_ = 0, until_ = -1e9;
};

// The word in the letters of the screen's "WARNING", twice their size: A, N, I and G out of its picture (184x96, 4 bits a
// pixel, GX I4), P out of its R; U, D and T, which it never wrote, in the same strokes. One byte a pixel, `w` by `h`.
bool updating_word(const uint8_t* i4, std::vector<uint8_t>& out, int& w, int& h, float& used);

}  // namespace launcher
