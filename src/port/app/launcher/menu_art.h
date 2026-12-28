// Melee's menu art, read from the player's disc: the main menu archive (MnMaAll.usd) holds the frames,
// cursor, preview pictures and background pieces of the game's own menus, and main.dol holds the text
// font. Nothing of the game is shipped with this program; without the files the launcher draws
// plain shapes instead.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "canvas.h"

namespace launcher {

// An HSD archive (.dat / .usd): a data block with a relocation table (which words are pointers) and
// named roots. Only reads; every offset is checked against the data before it is used.
class Archive {
public:
  bool load(std::vector<uint8_t> file);
  bool root(const char* name, uint32_t* offset) const;
  bool root_at(size_t index, uint32_t* offset) const;   // the index-th root, in the file's order
  size_t root_count() const { return roots_.size(); }
  const std::string& root_name(size_t index) const { return roots_[index].first; }
  bool pointer(uint32_t at, uint32_t* out) const;   // the word at `at` is a relocated pointer
  bool u32(uint32_t at, uint32_t* out) const;
  bool u16(uint32_t at, uint16_t* out) const;
  const uint8_t* bytes(uint32_t at, uint32_t size) const;
  uint32_t size() const { return data_size_; }

private:
  std::vector<uint8_t> file_;
  uint32_t data_size_ = 0;
  std::vector<uint32_t> relocations_;   // sorted
  std::vector<std::pair<std::string, uint32_t>> roots_;
};

struct ImageRef {
  uint32_t offset = 0, width = 0, height = 0, format = 0;
  uint32_t tlut_offset = 0, tlut_format = 0, tlut_entries = 0;
};

// Every texture of the models under a joint root, in the order the game's tree lists them, each
// image once.
std::vector<ImageRef> joint_textures(const Archive& a, const char* root);
// Every image of the texture animations under a material animation root, in order.
std::vector<ImageRef> animation_textures(const Archive& a, const char* root);

// Melee's text font (main.dol data): 287 glyphs of 32x32 I4, laid out as one atlas texture.
class Font {
public:
  // dol_read(address, dst, size): bytes of main.dol by console address.
  template <class Read> bool load(Canvas& canvas, Read&& dol_read);
  bool ready() const { return (bool)atlas_; }
  // Width in pixels of `text` at `px` pixels high.
  float width(const char* text, float px) const;
  // Draws with the top of the glyph cells at y. skew leans the letters right like the game's labels.
  void draw(Canvas& c, float x, float y, float px, Color color, const char* text, float skew = 0.0f) const;
  // Text laid out as the game's own text objects are (HSD_SisLib, hsd_3A76.c): its cells' own bearings, no extra
  // tracking, sx and sy across and down (1: a 32x32 cell). draw_sis: a box `w` wide from x, the cells' top at y;
  // align 0 left, 1 middle, 2 right; `fit`: narrowed to the box when wider.
  float width_sis(const char* text, float sx) const;
  void draw_sis(Canvas& c, float x, float y, float w, float sx, float sy, int align, bool fit, Color color, const char* text) const;

private:
  bool build(Canvas& canvas, const uint8_t* codes, const uint8_t* sjis, const uint8_t* metrics, const uint8_t* pixels);
  struct Glyph { int16_t index = -1; uint8_t left = 0, right = 0; };
  Glyph glyph_[128];
  Texture atlas_;
};

template <class Read> bool Font::load(Canvas& canvas, Read&& dol_read) {
  std::vector<uint8_t> codes(576), sjis(576), metrics(576), pixels(287 * 512);
  if (!dol_read(0x8040C680u, codes.data(), 576u) || !dol_read(0x8040C8C0u, sjis.data(), 576u) ||
      !dol_read(0x8040CB00u, metrics.data(), 576u) || !dol_read(0x8040CD40u, pixels.data(), (uint32_t)pixels.size()))
    return false;
  return build(canvas, codes.data(), sjis.data(), metrics.data(), pixels.data());
}

// The pieces of the main menu the launcher draws, loaded into the canvas.
struct MenuArt {
  Texture list_frame;      // the lavender list frame with 10 rows (152x276)
  Texture description;     // the description box with the striped corner (176x120)
  Texture preview_frame;   // the rounded preview window (120x96)
  Texture chevron;         // the arrow at a list's right edge (48x96)
  Texture cursor_glow;     // the light under the selected row (128x48)
  Texture cursor_cap;      // the emblem at the left end of the selected row (64x48)
  Texture header;          // "Main Menu" (168x28)
  Texture letters[5];      // background letters
  Texture ring;            // background circles
  Texture glow;            // background light spot (32x32)
  Texture streak;          // background light streak (4x32)
  Texture ribbon;          // "SmashBrothers" ribbon (192x20)
  // Preview pictures (line art), by the launcher's page.
  Texture preview_play, preview_video, preview_audio, preview_online, preview_game, preview_disc, preview_controls;
  int loaded = 0, wanted = 0;

  // `menu` is MnMaAll.usd as read from the disc.
  void load(Canvas& canvas, const Archive& menu);
};

}  // namespace launcher
