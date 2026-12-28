// The ping display (Settings > Online > Ping display): one line per other player of an online match in the top
// left, as Slippi Dolphin shows it.
//  - 480 lines and up: Melee's own text font, from the player's disc. Where the screen is wider than the picture the
//    lines go in the black bar at its left, drawn by the renderer when it presents; else (and on a CRT or the
//    MiSTer) into the game's picture.
//  - 240p: a 5x7 pixel font in the game's picture, every dot 2x2 of its 640x480, so it lands on whole lines.
// Into the picture means GX commands just before its display copy, with the game's GX state saved and put back
// around them and nothing in the game's memory.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "texture_snapshot.h"

namespace gx::osd {

struct PingLine {
  int port = 0;          // the player's game port, 0-3
  std::string name;      // UTF-8, shown as typed (accents dropped), cut to 10 letters; empty: none
  int ping_ms = 0;       // 0: not measured yet ("--")
  int color = -1;        // the player colour (0xRRGGBB) of a lobby match's player, for their P1-P4; -1: the port's
};

// From the game's thread, whenever the lines change (an empty list hides them). Lines not refreshed for a second
// disappear by themselves, so a match that ends or a connection that drops leaves nothing behind.
void set_ping_lines(const std::vector<PingLine>& lines);

// A few words in a small window over the place of Slippi's delay text ("Saved 0:12", the clip buttons). It opens out of
// its middle in 10 frames, stays 90 and closes the same way; another call changes the words and starts the 90 again.
// From the game's thread.
void show_notice(const std::string& words);

// The song's name as a match starts (Cosmetics > Audio's "Song name in a match"; agreed in mockups/cosmetics-audio/):
// "MUSIC" and the name on a dark band at the top right, under the timer's height. It slides in from the right in 24
// frames, stays until frame 230 and slides out by 254. Another call starts again with the new name. The game's thread.
void show_song(const std::string& name);

// A piece of a line as a picture (GX RGBA8): where it goes, in the game's 640x480 picture or in window pixels in the bar.
struct LinePicture {
  int x = 0, y = 0, w = 0, h = 0;
  int texture_w = 0, texture_h = 0;
  int place = 0;         // which piece of which line
  std::shared_ptr<const TextureSnapshot> texels;
};

// Once the disc is open: Melee's text font out of main.dol. Without it the pixel font stays.
void load_font();
// console: the picture goes to a CRT or the MiSTer, which has no bars. low_lines: at 240p.
void set_output(bool console, bool low_lines);
// The renderer, at each present: the black bar left of the picture (0: none), the window's height, the internal
// resolution's scale.
void set_window(int bar_w, int window_h, int scale);

// gx_core, at the game's display copy (the GX thread, or the game's thread unthreaded). in_bar: the lines go in the
// black bar (EfbCopy::ping_bar tells the renderer). take_commands: the commands of what goes into the picture (the
// lines unless they are in the bar, and the notice), or none, copied out under the lock; line_texels: the picture
// behind a texture address in them.
bool in_bar();
bool take_commands(std::vector<uint8_t>& out, bool lines);
std::shared_ptr<const TextureSnapshot> line_texels(uint32_t address);

// The renderer: the lines for a bar this wide in a window this high, opaque on black. None when they don't fit.
std::vector<LinePicture> bar_lines(int bar_w, int window_h);

// The same as the texture the renderers' own texture caches take.
template <class TextureRef> TextureRef texture_of(const LinePicture& p) {
  TextureRef t;
  t.addr = 0x1FFFFFE0u;   // no EFB copy is ever there
  t.width = (uint32_t)p.texture_w; t.height = (uint32_t)p.texture_h; t.format = 6;
  t.data = p.texels; t.used = true;
  return t;
}

}  // namespace gx::osd
