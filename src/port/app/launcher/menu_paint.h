// The launcher menu's own drawing (launcher.cpp), lent to its screens that live in files of their own
// (cosmetics_ui.cpp): the same frames, plates, tabs and letters, so they are the same menu.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <string>

#include "canvas.h"

namespace launcher {

struct MenuPaint {
  std::function<void(Canvas&, float x, float y, float px, Color, const std::string&, float skew, bool shadow)> text;
  std::function<float(const std::string&, float px)> width;
  Color light, panel;      // the menu's colour now: its frames', and its preview window's
  double time = 0;
  float flash = 0;         // 1 just after a press
};

namespace paint {
void frame_box(Canvas& c, float x0, float y0, float x1, float y1, float r, float w, Color col, Color inside, float glow = 12.0f);
void frame_edge(Canvas& c, float x0, float y0, float x1, float y1, float r, float w, Color col);
void round_box(Canvas& c, float x0, float y0, float x1, float y1, float r, Color top, Color bottom);
void striped_tab(Canvas& c, float x0, float y0, float x1, float y1, Color col);
void arrow(Canvas& c, float x, float cy, float h, bool right, Color col);
// The selected row's gold plate, pointed at the left, with the ring at its right end when it is tall enough; `now`: the
// menu's time, for the cap's glow. Returns the x its text must end before.
float gold_plate(Canvas& c, float x0, float x1, float y, float h, float now, float flash);
Color frame_colour(Color light);         // a list frame's edge for the menu's colour
}  // namespace paint

}  // namespace launcher
