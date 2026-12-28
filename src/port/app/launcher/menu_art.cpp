// Reading Melee's menu art from the disc: HSD archives (the game's model files), the textures in
// their joint and material-animation trees, and the text font in main.dol.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "menu_art.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <set>

#include "gx_texture.h"

namespace launcher {

namespace {
uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
constexpr int kMaxNodes = 20000;   // a damaged file cannot make a walk run forever
}  // namespace

// ---------------------------------------------------------------- archive
bool Archive::load(std::vector<uint8_t> file) {
  file_ = std::move(file);
  relocations_.clear(); roots_.clear(); data_size_ = 0;
  if (file_.size() < 0x20) return false;
  const uint32_t file_size = be32(&file_[0]), data_size = be32(&file_[4]), relocs = be32(&file_[8]);
  const uint32_t roots = be32(&file_[12]), refs = be32(&file_[16]);
  if (file_size > file_.size() || data_size > file_size - 0x20) return false;
  const uint64_t reloc_at = 0x20ull + data_size, root_at = reloc_at + 4ull * relocs;
  const uint64_t names_at = root_at + 8ull * ((uint64_t)roots + refs);
  if (names_at > file_size) return false;
  data_size_ = data_size;
  relocations_.reserve(relocs);
  for (uint32_t i = 0; i < relocs; ++i) relocations_.push_back(be32(&file_[reloc_at + 4ull * i]));
  std::sort(relocations_.begin(), relocations_.end());
  for (uint32_t i = 0; i < roots; ++i) {
    const uint32_t offset = be32(&file_[root_at + 8ull * i]), name = be32(&file_[root_at + 8ull * i + 4]);
    const uint64_t at = names_at + name;
    if (at >= file_size) continue;
    const char* s = (const char*)&file_[at];
    const size_t n = strnlen(s, file_size - at);
    roots_.emplace_back(std::string(s, n), offset);
  }
  return true;
}

bool Archive::root(const char* name, uint32_t* offset) const {
  for (const auto& r : roots_)
    if (r.first == name && r.second < data_size_) { *offset = r.second; return true; }
  return false;
}

bool Archive::root_at(size_t index, uint32_t* offset) const {
  if (index >= roots_.size()) return false;
  *offset = roots_[index].second;
  return true;
}

const uint8_t* Archive::bytes(uint32_t at, uint32_t size) const {
  if (at > data_size_ || size > data_size_ - at) return nullptr;
  return &file_[0x20 + at];
}
bool Archive::u32(uint32_t at, uint32_t* out) const { const uint8_t* p = bytes(at, 4); if (!p) return false; *out = be32(p); return true; }
bool Archive::u16(uint32_t at, uint16_t* out) const { const uint8_t* p = bytes(at, 2); if (!p) return false; *out = be16(p); return true; }
bool Archive::pointer(uint32_t at, uint32_t* out) const {
  if (!std::binary_search(relocations_.begin(), relocations_.end(), at)) return false;
  return u32(at, out) && *out < data_size_;
}

// ---------------------------------------------------------------- textures in the trees
namespace {
bool image_at(const Archive& a, uint32_t desc, uint32_t tlut, ImageRef* out) {
  uint32_t data = 0, format = 0; uint16_t w = 0, h = 0;
  if (!a.pointer(desc, &data) || !a.u16(desc + 4, &w) || !a.u16(desc + 6, &h) || !a.u32(desc + 8, &format)) return false;
  if (!w || !h || w > 1024 || h > 1024 || format > 14) return false;
  if (!a.bytes(data, gx::texture_level_bytes(w, h, format))) return false;
  *out = ImageRef{};
  out->offset = data; out->width = w; out->height = h; out->format = format;
  if (format == 8 || format == 9 || format == 10) {
    uint32_t palette = 0, palette_format = 0; uint16_t entries = 0;
    if (!tlut || !a.pointer(tlut, &palette) || !a.u32(tlut + 4, &palette_format) || !a.u16(tlut + 12, &entries)) return false;
    if (!entries || palette_format > 2 || !a.bytes(palette, entries * 2u)) return false;
    out->tlut_offset = palette; out->tlut_format = palette_format; out->tlut_entries = entries;
  }
  return true;
}

void add_unique(std::vector<ImageRef>& out, std::set<uint32_t>& seen, const ImageRef& r) {
  if (seen.insert(r.offset).second) out.push_back(r);
}
}  // namespace

std::vector<ImageRef> joint_textures(const Archive& a, const char* root) {
  std::vector<ImageRef> out;
  std::set<uint32_t> seen;
  uint32_t top = 0;
  if (!a.root(root, &top)) return out;
  int budget = kMaxNodes;
  // Depth first, child before next sibling, as the game's own tree walk.
  std::function<void(uint32_t)> walk = [&](uint32_t joint) {
    for (bool more = true; more && budget-- > 0;) {
      uint32_t flags = 0, dobj = 0, child = 0, next = 0;
      if (!a.u32(joint + 4, &flags)) return;
      // Particle and spline joints keep something else where the model list would be.
      if (!(flags & 0x4020u) && a.pointer(joint + 0x10, &dobj)) {
        for (int d = 0; d < 256 && budget-- > 0; ++d) {
          uint32_t mobj = 0, tobj = 0;
          if (a.pointer(dobj + 8, &mobj) && a.pointer(mobj + 8, &tobj)) {
            for (int t = 0; t < 8; ++t) {
              uint32_t desc = 0, tlut = 0;
              a.pointer(tobj + 0x50, &tlut);
              ImageRef r;
              if (a.pointer(tobj + 0x4C, &desc) && image_at(a, desc, tlut, &r)) add_unique(out, seen, r);
              if (!a.pointer(tobj + 4, &tobj)) break;
            }
          }
          if (!a.pointer(dobj + 4, &dobj)) break;
        }
      }
      if (a.pointer(joint + 8, &child)) walk(child);
      more = a.pointer(joint + 0xC, &next);
      joint = next;
    }
  };
  walk(top);
  return out;
}

std::vector<ImageRef> animation_textures(const Archive& a, const char* root) {
  std::vector<ImageRef> out;
  std::set<uint32_t> seen;
  uint32_t top = 0;
  if (!a.root(root, &top)) return out;
  int budget = kMaxNodes;
  std::function<void(uint32_t)> walk = [&](uint32_t joint) {
    for (bool more = true; more && budget-- > 0;) {
      uint32_t matanim = 0, child = 0, next = 0;
      for (bool m = a.pointer(joint + 8, &matanim); m && budget-- > 0; m = a.pointer(matanim, &matanim)) {
        uint32_t texanim = 0;
        for (bool t = a.pointer(matanim + 8, &texanim); t && budget-- > 0; t = a.pointer(texanim, &texanim)) {
          uint32_t images = 0, tluts = 0; uint16_t n_images = 0, n_tluts = 0;
          if (!a.pointer(texanim + 0xC, &images) || !a.u16(texanim + 0x14, &n_images)) continue;
          const bool has_tluts = a.pointer(texanim + 0x10, &tluts) && a.u16(texanim + 0x16, &n_tluts) && n_tluts;
          for (uint32_t i = 0; i < n_images && i < 512; ++i) {
            uint32_t desc = 0, tlut = 0;
            if (!a.pointer(images + 4 * i, &desc)) continue;
            if (has_tluts) a.pointer(tluts + 4 * std::min<uint32_t>(i, n_tluts - 1u), &tlut);
            ImageRef r;
            if (image_at(a, desc, tlut, &r)) add_unique(out, seen, r);
          }
        }
      }
      if (a.pointer(joint, &child)) walk(child);
      more = a.pointer(joint + 4, &next);
      joint = next;
    }
  };
  walk(top);
  return out;
}

// ---------------------------------------------------------------- font
namespace {
// Shift-JIS of the full-width form the game stores for each printable ASCII character.
uint16_t sjis_for(char c) {
  if (c >= '0' && c <= '9') return (uint16_t)(0x824F + (c - '0'));
  if (c >= 'A' && c <= 'Z') return (uint16_t)(0x8260 + (c - 'A'));
  if (c >= 'a' && c <= 'z') return (uint16_t)(0x8281 + (c - 'a'));
  switch (c) {
    case ',': return 0x8143; case '.': return 0x8144; case ':': return 0x8146; case ';': return 0x8147;
    case '?': return 0x8148; case '!': return 0x8149; case '^': return 0x814F; case '_': return 0x8151;
    case '/': return 0x815E; case '~': return 0x8160; case '|': return 0x8162; case '\'': return 0x8166;
    case '"': return 0x8168; case '(': return 0x8169; case ')': return 0x816A; case '[': return 0x816D;
    case ']': return 0x816E; case '{': return 0x816F; case '}': return 0x8170; case '+': return 0x817B;
    case '-': return 0x817C; case '=': return 0x8181; case '<': return 0x8183; case '>': return 0x8184;
    case '$': return 0x8190; case '%': return 0x8193; case '#': return 0x8194; case '&': return 0x8195;
    case '*': return 0x8196; case '@': return 0x8197;
    default: return 0;
  }
}
constexpr int kGlyphs = 287, kAtlasW = 1024, kAtlasH = 288;   // 32 glyphs of 32x32 a row
constexpr float kTracking = 2.5f;                             // the game's tight fit made digits touch
}  // namespace

bool Font::build(Canvas& canvas, const uint8_t* codes, const uint8_t* sjis, const uint8_t* metrics, const uint8_t* pixels) {
  for (Glyph& g : glyph_) g = Glyph{};
  for (int c = 32; c < 127; ++c) {
    const uint16_t want = sjis_for((char)c);
    if (!want) continue;
    for (int i = 0; i < 288; ++i) {
      if (be16(sjis + i * 2) != want) continue;
      const int t = be16(codes + i * 2) - 0x2000;
      if (t >= 0 && t < kGlyphs) glyph_[c] = Glyph{(int16_t)t, metrics[t * 2], metrics[t * 2 + 1]};
      break;
    }
  }
  // A disc whose main.dol is not the retail one can hold other data here: every letter and digit
  // must be mapped and have ink.
  int inked = 0, checked = 0;
  for (const char* p = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"; *p; ++p) {
    const int g = glyph_[(unsigned char)*p].index;
    if (g < 0) continue;
    ++checked;
    int ink = 0;
    for (int i = 0; i < 512; ++i) ink += (pixels[g * 512 + i] >> 4) > 4;
    if (ink >= 8) ++inked;
  }
  if (checked < 36 || inked < checked) return false;
  // The atlas in I4's own layout: 8x8 tiles of 32 bytes, row by row; a glyph is 4x4 tiles.
  std::vector<uint8_t> atlas((size_t)kAtlasW * kAtlasH / 2, 0);
  constexpr int kTilesAcross = kAtlasW / 8;
  for (int g = 0; g < kGlyphs; ++g)
    for (int t = 0; t < 16; ++t) {
      const int tx = (g % 32) * 4 + t % 4, ty = (g / 32) * 4 + t / 4;
      std::memcpy(&atlas[((size_t)ty * kTilesAcross + tx) * 32], pixels + g * 512 + t * 32, 32);
    }
  atlas_ = canvas.upload(atlas.data(), atlas.size(), kAtlasW, kAtlasH, I4);
  return (bool)atlas_;
}

float Font::width(const char* text, float px) const {
  const float k = px / 32.0f;
  float w = 0.0f;
  for (const char* p = text; *p; ++p) {
    const unsigned char ch = (unsigned char)*p;
    if (ch == ' ' || ch >= 128 || glyph_[ch].index < 0) { w += 13.0f * k; continue; }
    w += (32.0f - (float)(glyph_[ch].left + glyph_[ch].right - 2) + kTracking) * k;
  }
  return w;
}

float Font::width_sis(const char* text, float sx) const {
  float w = 0.0f;
  for (const char* p = text; *p; ++p) {
    const unsigned char ch = (unsigned char)*p;
    if (ch == ' ' || ch >= 128 || glyph_[ch].index < 0) { w += 16.0f * sx; continue; }
    w += (32.0f - (float)(glyph_[ch].left + glyph_[ch].right - 2)) * sx;
  }
  return w;
}

void Font::draw_sis(Canvas& c, float x, float y, float w, float sx, float sy, int align, bool fit, Color color, const char* text) const {
  if (!atlas_) return;
  const float full = width_sis(text, sx);
  float k = 1.0f, pen = x;
  if (fit && full > w && full > 0.0f) k = std::max(0.0f, w) / full;
  else if (align == 1) pen += (w - full) * 0.5f;
  else if (align == 2) pen += w - full;
  const float cw = 32.0f * sx * k, chh = 32.0f * sy;
  for (const char* p = text; *p; ++p) {
    const unsigned char ch = (unsigned char)*p;
    if (ch == ' ' || ch >= 128 || glyph_[ch].index < 0) { pen += 16.0f * sx * k; continue; }
    const Glyph& g = glyph_[ch];
    const float x0 = pen - (float)(g.left - 1) * sx * k;
    const float u0 = (float)((g.index % 32) * 32) / kAtlasW, v0 = (float)((g.index / 32) * 32) / kAtlasH;
    c.image(atlas_, x0, y, x0 + cw, y + chh, u0, v0, u0 + 32.0f / kAtlasW, v0 + 32.0f / kAtlasH, color, Blend::Mask);
    pen += (32.0f - (float)(g.left + g.right - 2)) * sx * k;
  }
}

void Font::draw(Canvas& c, float x, float y, float px, Color color, const char* text, float skew) const {
  if (!atlas_) return;
  const float k = px / 32.0f, lean = skew * px;
  float pen = x;
  for (const char* p = text; *p; ++p) {
    const unsigned char ch = (unsigned char)*p;
    if (ch == ' ' || ch >= 128 || glyph_[ch].index < 0) { pen += 13.0f * k; continue; }
    const Glyph& g = glyph_[ch];
    const float x0 = pen - (float)(g.left - 1) * k;
    const float u0 = (float)((g.index % 32) * 32) / kAtlasW, v0 = (float)((g.index / 32) * 32) / kAtlasH;
    const float u1 = u0 + 32.0f / kAtlasW, v1 = v0 + 32.0f / kAtlasH;
    const Vertex2D v[4] = {{x0 + lean, y, u0, v0, color}, {x0 + px + lean, y, u1, v0, color},
                           {x0 + px, y + px, u1, v1, color}, {x0, y + px, u0, v1, color}};
    c.quad(v, &atlas_, Blend::Mask);
    pen += (32.0f - (float)(g.left + g.right - 2) + kTracking) * k;
  }
}

// ---------------------------------------------------------------- the menu's pieces
namespace {
struct Want { const std::vector<ImageRef>* list; size_t index; uint32_t w, h, format; Texture* out; };
}  // namespace

void MenuArt::load(Canvas& canvas, const Archive& menu) {
  const std::vector<ImageRef> panel = joint_textures(menu, "MenMainPanel_Top_joint");
  const std::vector<ImageRef> cursor = joint_textures(menu, "MenMainCursor_Top_joint");
  const std::vector<ImageRef> preview = joint_textures(menu, "MenMainConTop_Top_joint");
  const std::vector<ImageRef> preview_anim = animation_textures(menu, "MenMainConTop_Top_matanim_joint");
  const std::vector<ImageRef> back = joint_textures(menu, "MenMainBack_Top_joint");
  const std::vector<ImageRef> back_anim = animation_textures(menu, "MenMainBack_Top_matanim_joint");
  // Each piece by its place in the game's tree and its size and format (NTSC 1.02 MnMaAll.usd);
  // a piece that is not where it should be is left out.
  const Want wants[] = {
      {&panel, 28, 152, 276, IA4, &list_frame},       {&panel, 7, 176, 120, IA4, &description},
      {&panel, 8, 48, 96, IA4, &chevron},             {&panel, 20, 168, 28, I4, &header},
      {&cursor, 6, 128, 48, I8, &cursor_glow},        {&cursor, 0, 64, 48, IA4, &cursor_cap},
      {&preview, 0, 120, 96, I4, &preview_frame},     {&preview, 6, 216, 144, I4, &preview_play},
      {&preview, 7, 124, 104, I4, &preview_controls},
      {&preview_anim, 28, 128, 104, I4, &preview_video}, {&preview_anim, 26, 128, 104, I4, &preview_audio},
      {&preview_anim, 27, 128, 104, I4, &preview_online}, {&preview_anim, 25, 128, 104, I4, &preview_game},
      {&preview_anim, 32, 128, 104, I4, &preview_disc},
      {&back, 6, 32, 32, I4, &glow},                  {&back, 15, 4, 32, I8, &streak},
      {&back, 21, 80, 80, I4, &ring},                 {&back, 8, 192, 20, I4, &ribbon},
      {&back_anim, 0, 64, 64, I4, &letters[0]},       {&back_anim, 1, 64, 64, I4, &letters[1]},
      {&back_anim, 2, 64, 64, I4, &letters[2]},       {&back_anim, 0, 64, 64, I4, &letters[3]},
      {&back_anim, 3, 64, 64, I4, &letters[4]},
  };
  for (const Want& w : wants) {
    ++wanted;
    if (w.index >= w.list->size()) continue;
    const ImageRef& r = (*w.list)[w.index];
    if (r.width != w.w || r.height != w.h || r.format != w.format) continue;
    const uint32_t bytes = gx::texture_level_bytes(r.width, r.height, r.format);
    const uint8_t* texels = menu.bytes(r.offset, bytes);
    const uint8_t* palette = r.tlut_entries ? menu.bytes(r.tlut_offset, r.tlut_entries * 2) : nullptr;
    if (!texels) continue;
    *w.out = canvas.upload(texels, bytes, (int)r.width, (int)r.height, (uint8_t)r.format, palette, (int)r.tlut_entries,
                           (uint8_t)r.tlut_format);
    if (*w.out) ++loaded;
  }
}

}  // namespace launcher
