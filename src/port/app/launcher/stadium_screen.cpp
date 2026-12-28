// Pokemon Stadium's big screen (stadium_screen.h). grpstadium.c's names: grStadium_801D2278 (its
// start), grStadium_801D2344 (each frame), grStadium_801D2528 (a mode entered), grStadium_801D2A60
// (the next mode picked), grStadium_801D1EF8 (the joints each mode shows), grStadium_801D3460 /
// 801D3A0C / 801D3BBC / 801D4194 (the text of modes 1, 9, 14 and 0), grStadium_801D32D0 (whether a
// close-up's fighter is far enough inside the picture).
//
// SIS strings (the stage file's SIS_GrPStadiumData: [0] its glyphs, 32x32 I4 each, [1] their left
// and right margins, then the strings): 0x00 end, 0x03 new line, 0x07 x y (s16: where the pen is),
// 0x0C r g b / 0x0D (a colour and back), 0x0E x y (u16 /256: a size and back with 0x0F), 0x10 /
// 0x11 (lines centred and back), 0x16 / 0x17 (glyphs by their own widths and back), 0x1A a space,
// 0x20xx a glyph of main.dol's font, 0x40xx one of the file's own.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "stadium_screen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace launcher {

namespace {
uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// The fighters' names (gm_80160A60) are read from main.dol, Shift-JIS, by external id: the US game's table.
constexpr uint32_t kNameTable = 0x803D4FDCu;

// ASCII as the game's text library takes it: its full-width Shift-JIS twin.
uint16_t sjis_of(char c) {
  if (c >= '0' && c <= '9') return (uint16_t)(0x824F + (c - '0'));
  if (c >= 'A' && c <= 'Z') return (uint16_t)(0x8260 + (c - 'A'));
  if (c >= 'a' && c <= 'z') return (uint16_t)(0x8281 + (c - 'a'));
  switch (c) {
    case ' ': return 0x8140; case ':': return 0x8146; case '.': return 0x8144; case '!': return 0x8149;
    case '-': return 0x817C; case '&': return 0x8195;
    default: return 0;
  }
}

// The pictures each mode leaves showing (grStadium_801D1EF8: xE6's bits to joints).
uint32_t joints_of(int mode) {
  switch (mode) {
    case 15: return 1u << 8;   // 0x20
    case 16: return 1u << 5;   // 0x80
    case 2: return 1u << 6;    // 0x01
    case 3: return 1u << 3;    // 0x02
    case 4: return 1u << 4;    // 0x04
    case 5: return 1u << 9;    // 0x10
    case 6: return 1u << 7;    // 0x08
    default: return 1u << 2;   // 0x40: the surface the text and the pictures are on
  }
}

// yakumono_param's fields (grPStadium_YakumonoParam) by offset / 4.
enum : int { kTextTime = 0x20 / 4, kKoTime = 0x24 / 4, kNoticeTime = 0x28 / 4, kNamesTime = 0x2C / 4, kCloseMin = 0x30 / 4, kCloseMax = 0x34 / 4,
             kWideMin = 0x38 / 4, kWideMax = 0x3C / 4 };
// HSD_SisLib_803A67EC puts ASCII digits, spaces, ':' and '.' 12 closer (0x0A F400); marked on their glyphs here.
constexpr uint16_t kTight = 0x8000;
}  // namespace

bool StadiumScreen::load(Canvas& canvas, const Archive& a, const FighterFiles& files) {
  canvas_ = &canvas;
  strings_.clear();
  uint32_t sis = 0, glyphs = 0, widths = 0;
  if (!a.root("SIS_GrPStadiumData", &sis) || !a.pointer(sis, &glyphs) || !a.pointer(sis + 4, &widths)) return false;
  // The file's glyphs run up to their margins; the margins up to the first string.
  uint32_t first_string = 0xFFFFFFFFu;
  for (uint32_t i = 2; i < 64; ++i) {
    uint32_t p = 0;
    if (!a.pointer(sis + 4 * i, &p)) break;
    first_string = std::min(first_string, p);
  }
  // The margins (2 bytes a glyph) run up to the next block of the table (the glyphs, or a string);
  // the glyphs are 512 bytes each, as many as there are margins.
  uint32_t widths_end = glyphs > widths ? glyphs : 0xFFFFFFFFu;
  if (first_string > widths) widths_end = std::min(widths_end, first_string);
  if (widths_end == 0xFFFFFFFFu || widths_end <= widths || widths_end - widths > 0x2000) return false;
  const uint32_t count = (widths_end - widths) / 2;
  if (const uint8_t* b = a.bytes(widths, count * 2)) sis_widths_.assign(b, b + count * 2);
  for (uint32_t n = count; n > 0; --n)
    if (const uint8_t* b = a.bytes(glyphs, n * 512)) { sis_glyphs_.assign(b, b + n * 512); break; }
  if (sis_glyphs_.empty()) return false;
  for (uint32_t i = 0; i < 64; ++i) {
    uint32_t p = 0;
    if (i >= 2 && !a.pointer(sis + 4 * i, &p)) break;
    std::vector<uint8_t> s;
    if (i >= 2) {
      // Read with each command's arguments, so a zero inside one is not taken for the end.
      for (uint32_t q = p, guard = 0; guard < 4096; ++guard) {
        const uint8_t* c = a.bytes(q, 1);
        if (!c || *c == 0) break;
        int n = 1;
        if (*c >= 0x20) n = 2;
        else if (*c == 0x05) n = 3;
        else if (*c == 0x06 || *c == 0x07 || *c == 0x0A || *c == 0x0E) n = 5;
        else if (*c == 0x0C) n = 4;
        const uint8_t* all = a.bytes(q, (uint32_t)n);
        if (!all) break;
        s.insert(s.end(), all, all + n);
        q += (uint32_t)n;
      }
    }
    strings_.push_back(std::move(s));
  }
  uint32_t y = 0;
  if (a.root("yakumono_param", &y))
    if (const uint8_t* b = a.bytes(y, 0x52)) {
      for (int i = 0; i < 0x48 / 4; ++i) params_[i] = (int32_t)be32(b + 4 * i);
      std::memcpy(tint_, b + 0x1C, 3);
      for (int i = 0; i < 5; ++i) weights_[i] = (int16_t)be16(b + 0x48 + 2 * i);
    }
  // main.dol's font (HSD_SisLib_8040C680 codes, 8040C8C0 Shift-JIS, 8040CB00 margins, 8040CD40 glyphs).
  font_codes_.assign(576, 0); font_sjis_.assign(576, 0); font_metrics_.assign(576, 0); font_pixels_.assign(287 * 512, 0);
  if (!files.dol_read || !files.dol_read(0x8040C680u, font_codes_.data(), 576u) || !files.dol_read(0x8040C8C0u, font_sjis_.data(), 576u) ||
      !files.dol_read(0x8040CB00u, font_metrics_.data(), 576u) || !files.dol_read(0x8040CD40u, font_pixels_.data(), (uint32_t)font_pixels_.size()))
    font_pixels_.clear();
  for (uint32_t i = 0; i < names_.size(); ++i) {
    names_[i].clear();
    uint8_t at[4] = {}, ch[2] = {};
    if (!files.dol_read || !files.dol_read(kNameTable + 4 * i, at, 4u)) continue;
    for (uint32_t k = 0; k < 64 && files.dol_read(be32(at) + k, ch, 1u) && ch[0]; ++k) names_[i].push_back((char)ch[0]);
  }
  // The images: the text (250x160 RGB565, as lb_800122C8 makes it) and the two pictures.
  text_.assign((size_t)kTextW * kTextH * 3, 0.0f);
  std::vector<uint8_t> black((size_t)252 * kTextH * 2, 0);
  text_tex_ = canvas.upload(black.data(), black.size(), kTextW, kTextH, RGB565);
  std::vector<uint8_t> big((size_t)640 * 480 * 2, 0);
  for (Texture& t : feed_tex_) {
    t = canvas.upload(big.data(), big.size(), 640, 480, RGB565);
    t.width = 640; t.height = 406;
  }
  drawn_.clear();
  frame_ = INT32_MIN;
  return text_tex_.addr != 0;
}

void StadiumScreen::set_match(const replay::Frames* frames, int timer_seconds, const int characters[4], ScreenPos pos) {
  frames_ = frames;
  timer_ = timer_seconds;
  for (int i = 0; i < 4; ++i) characters_[i] = characters[i];
  pos_ = std::move(pos);
  frame_ = INT32_MIN;
  drawn_.clear();
}

// HSD_Randf / HSD_Randi stand-ins: the same sequence every time the match is shown.
float StadiumScreen::rand01(State& s) const {
  s.rng = s.rng * 1664525u + 1013904223u;
  return (float)(s.rng >> 8) / 16777216.0f;
}
int StadiumScreen::randi(State& s, int n) const { return n > 0 ? std::min(n - 1, (int)(rand01(s) * (float)n)) : 0; }

int StadiumScreen::next_port(int from) const {
  // grStadium_801D2528 case 8: the next player that is there, after the last one shown.
  int p = from + 1;
  for (int tries = 0; tries < 12; ++tries, ++p) {
    if (p >= 6) p = 0;
    if (p < 4 && characters_[p] >= 0) return p;
  }
  return -1;
}

bool StadiumScreen::closeup_ok(int port, int32_t frame) const {
  if (port < 0 || !frames_) return false;
  if (frames_->stadium_box) {
    // Slippi's PSCameraIndependentMonitor: the close-up stays while the fighter is inside a fixed box, where it was at
    // the end of the frame before (47 of the game's 47 close-ups cut short end on this frame, over 12 matches).
    const replay::FighterFrame* b = frames_->at(port, 0, frame - 1);
    return b && b->action > 0x0B && b->x >= -120.0f && b->x <= 120.0f && b->y >= -20.0f && b->y <= 80.0f;
  }
  // grStadium_801D32D0: the 124x80 box around the fighter's camera point fits in the picture.
  if (!pos_) return false;
  const replay::FighterFrame* f = frames_->at(port, 0, frame);
  if (!f || f->action <= 0x0B) return false;
  float x = 0, y = 0;
  if (!pos_(port, frame, x, y)) return false;
  return x - 62.0f >= 0.0f && x - 62.0f + 124.0f <= 640.0f && y - 40.0f >= 0.0f && y - 40.0f + 80.0f <= 480.0f;
}

void StadiumScreen::enter(State& s, int mode, int32_t frame) const {
  (void)frame;
  s.prev = s.mode;
  s.mode = mode;
  switch (mode) {
    case 1: case 15: case 16: s.timer = params_[kTextTime]; break;
    case 9: s.timer = params_[kKoTime]; break;
    case 14: s.timer = params_[kNamesTime]; break;
    case 2: case 3: case 4: case 5: case 6: s.timer = params_[kNoticeTime]; break;
    case 7: {
      const int a = params_[kWideMin], b = params_[kWideMax];
      s.timer = b > a ? a + randi(s, b - a) : b < a ? b + randi(s, a - b) : b;
      break;
    }
    case 8: {
      const int a = params_[kCloseMin], b = params_[kCloseMax];
      s.timer = b > a ? a + randi(s, b - a) : b < a ? b + randi(s, a - b) : b;
      s.closeup = next_port(s.closeup >= 6 ? -1 : s.closeup);
      if (s.closeup < 0) s.timer = -1;
      break;
    }
    default: break;
  }
}

void StadiumScreen::pick(State& s, int32_t frame) const {
  int next = 1;
  if (s.picks >= weights_[4]) {
    s.picks = 0;
    next = 14;
  } else {
    const float total = (float)(weights_[0] + weights_[1] + weights_[2] + weights_[3]);
    for (int tries = 0; tries < 64; ++tries) {
      float v = rand01(s) * total - (float)weights_[0];
      if (v < 0) next = 8;
      else if ((v -= (float)weights_[2]) < 0) next = 7;
      else if ((v -= (float)weights_[1]) < 0) next = 1;
      else if ((v -= (float)weights_[3]) < 0) next = 15;
      else next = 1;
      if (next != s.mode && next != s.prev) break;
    }
  }
  ++s.picks;
  enter(s, next, frame);
}

void StadiumScreen::update(int32_t frame) {
  if (!loaded()) return;
  // Stepped from the start of the match (cheap): the mode is the same however the frame is reached.
  State s;
  s.rng = 0x5EED0000u ^ (frames_ ? frames_->start_seed : 0u);   // (never from the last frame: a live match's moves on)
  int stocks[4] = {-1, -1, -1, -1};
  if (frame >= 0) {
    enter(s, 1, 0);   // grStadium_801D4150 when the match starts, before the screen's own step that frame
    for (int32_t f = 0; f <= frame; ++f) {
      // A player out of the match (ifStatus_TriggerStockLoss -> gm_8016B8D4 -> grStadium_801D3B4C,
      // only when its last stock goes): "Player n Defeated". A replay may stop a player's frames
      // there, so a player down to its last stock whose frames end is out too.
      int ko = -1;
      for (int p = 0; p < 4 && frames_; ++p) {
        const replay::FighterFrame* x = frames_->at(p, 0, f);
        if (!x || !x->have) {
          if (stocks[p] == 1 && f > frames_->first + 1) { ko = p; stocks[p] = 0; }
          continue;
        }
        if (stocks[p] > 0 && x->stocks == 0) ko = p;
        stocks[p] = x->stocks;
      }
      // The ground is about to change (grStadium_801D4548's step 2): which one is coming.
      int notice = 0;
      if (frames_)
        for (const replay::StageEvent& e : frames_->grounds)
          if (e.what == 3 && e.frame + 1 == f) notice = e.kind == 3 ? 3 : e.kind == 4 ? 4 : e.kind == 9 ? 5 : e.kind == 6 ? 6 : 2;
      if (notice) enter(s, notice, f);
      if (ko >= 0) { s.closeup = ko; enter(s, 9, f); }
      switch (s.mode) {
        case 8:
          if (s.timer-- < 0 || !closeup_ok(s.closeup, f)) pick(s, f);
          break;
        default:
          if (s.timer-- < 0) pick(s, f);
          break;
      }
    }
  } else {
    s.mode = frame < -39 ? 10 : 11;   // the countdown's (grStadium_801D4084, 801D4040 at GO!)
  }
  mode_ = s.mode;
  shown_ = joints_of(s.mode);
  closeup_port_ = s.mode == 8 || s.mode == 9 ? s.closeup : -1;
  if (s.mode == 8 && pos_) pos_(s.closeup, frame, closeup_x_, closeup_y_);
  frame_ = frame;
  if (!picture()) render_text(frame);
}

const Texture& StadiumScreen::surface() const {
  if (mode_ == 7) return feed_tex_[0];
  if (mode_ == 8) return feed_tex_[1];
  return text_tex_;
}

bool StadiumScreen::copy_request(float& x, float& y, float& w, float& h, Texture& into) const {
  if (mode_ == 7) {   // grStadium_801D2FD0: the picture below the top band
    x = 0; y = 36; w = 640; h = 406;
    into = feed_tex_[0];
    return true;
  }
  if (mode_ == 8) {   // grStadium_801D3084: 124x80 around the fighter, on even pixels
    x = std::floor(std::clamp(closeup_x_ - 62.0f, 0.0f, 640.0f - 124.0f) / 2.0f) * 2.0f;
    y = std::floor(std::clamp(closeup_y_ - 40.0f, 0.0f, 480.0f - 80.0f) / 2.0f) * 2.0f;
    w = 124; h = 80;
    into = feed_tex_[1];
    return true;
  }
  return false;
}

void StadiumScreen::copied(int w, int h) {
  Texture& t = feed_tex_[mode_ == 8 ? 1 : 0];
  if (w >= 2 && h >= 2 && w <= 640 && h <= 480) { t.width = (uint16_t)w; t.height = (uint16_t)h; }
}

// ---------------------------------------------------------------- the text

bool StadiumScreen::glyph(uint16_t code, Glyph& out) const {
  const int hi = code >> 8, lo = code & 0xFF;
  if (hi >= 0x40 && hi < 0x60) {   // the stage file's own
    const size_t i = (size_t)((hi - 0x40) << 8 | lo);
    if ((i + 1) * 512 > sis_glyphs_.size()) return false;
    out.pixels = &sis_glyphs_[i * 512];
    out.left = i * 2 + 1 < sis_widths_.size() ? sis_widths_[i * 2] : 0;
    out.right = i * 2 + 1 < sis_widths_.size() ? sis_widths_[i * 2 + 1] : 0;
    return true;
  }
  if (hi >= 0x20 && hi < 0x40) {   // main.dol's
    const size_t i = (size_t)((hi - 0x20) << 8 | lo);
    if (font_pixels_.empty() || (i + 1) * 512 > font_pixels_.size()) return false;
    out.pixels = &font_pixels_[i * 512];
    out.left = font_metrics_[i * 2];
    out.right = font_metrics_[i * 2 + 1];
    return true;
  }
  return false;
}

// HSD_SisLib_803A6B98's characters: Shift-JIS (and ASCII as its full-width twin) through the font's table.
std::vector<uint16_t> StadiumScreen::sjis_glyphs(const std::string& text) const {
  std::vector<uint16_t> out;
  for (size_t i = 0; i < text.size(); ++i) {
    const uint8_t c = (uint8_t)text[i];
    uint16_t code = 0;
    if (c >= 0x81 && i + 1 < text.size()) { code = (uint16_t)(c << 8 | (uint8_t)text[i + 1]); ++i; }
    else code = sjis_of((char)c);
    const uint16_t tight = c == ' ' || c == ':' || c == '.' || (c >= '0' && c <= '9') ? kTight : 0;
    for (int k = 0; k < 288 && code; ++k)
      if (be16(&font_sjis_[(size_t)k * 2]) == code) { out.push_back((uint16_t)(be16(&font_codes_[(size_t)k * 2]) | tight)); break; }
  }
  return out;
}

// How far a glyph moves the pen, in font pixels (HSD_SisLib_803A84BC): its cell, or its own width and 2 when kerned.
float StadiumScreen::glyph_step(uint16_t code, bool kern) const {
  Glyph g;
  const bool have = glyph(code & (uint16_t)~kTight, g);
  if (kern) return 32.0f - (have ? (float)(g.left + g.right) - 2.0f : 0.0f);
  return code & kTight ? 20.0f : 32.0f;
}

float StadiumScreen::line_width(const std::vector<uint16_t>& glyphs, float sx, bool kern) const {
  float w = 0;
  for (uint16_t g : glyphs) w += glyph_step(g, kern) * sx;
  return w;
}

void StadiumScreen::draw_glyph(uint16_t code, float x, float y, float sx, float sy, const uint8_t* rgb) {
  Glyph g;
  if (!glyph(code, g)) return;
  // 32x32 I4 in 8x8 tiles; sampled with bilinear filtering, as the glyph quads are drawn.
  auto texel = [&](int u, int v) -> float {
    u = std::clamp(u, 0, 31); v = std::clamp(v, 0, 31);
    const uint8_t b = g.pixels[((v / 8) * 4 + u / 8) * 32 + (v % 8) * 4 + (u % 8) / 2];
    return (float)((u & 1) ? (b & 15) : (b >> 4)) / 15.0f;
  };
  const int x0 = std::max(0, (int)std::floor(x)), x1 = std::min(kTextW, (int)std::ceil(x + 32.0f * sx));
  const int y0 = std::max(0, (int)std::floor(y)), y1 = std::min(kTextH, (int)std::ceil(y + 32.0f * sy));
  for (int py = y0; py < y1; ++py)
    for (int px = x0; px < x1; ++px) {
      const float u = ((float)px + 0.5f - x) / sx - 0.5f, v = ((float)py + 0.5f - y) / sy - 0.5f;
      if (u < -0.5f || v < -0.5f || u > 31.5f || v > 31.5f) continue;
      const int iu = (int)std::floor(u), iv = (int)std::floor(v);
      const float fu = u - (float)iu, fv = v - (float)iv;
      const float a = (texel(iu, iv) * (1 - fu) + texel(iu + 1, iv) * fu) * (1 - fv) + (texel(iu, iv + 1) * (1 - fu) + texel(iu + 1, iv + 1) * fu) * fv;
      if (a <= 0.0f) continue;
      float* d = &text_[((size_t)py * kTextW + (size_t)px) * 3];
      for (int k = 0; k < 3; ++k) d[k] = d[k] * (1 - a) + (float)rgb[k] / 255.0f * a;
    }
}

// A line's glyphs stand on its bottom, and its height is at least a whole cell (the text's size before the line sets
// its own): small text sits lower than the position given. `fit`: squeezed into the box's width (default_fitting).
void StadiumScreen::draw_line(const std::vector<uint16_t>& glyphs, float x, float y, float sx, float sy, const uint8_t* rgb, bool kern, bool fit) {
  const float w = line_width(glyphs, sx, kern);
  const float squeeze = fit && w > (float)kTextW ? (float)kTextW / w : 1.0f;
  x -= w * squeeze * 0.5f;
  y += std::max(0.0f, 32.0f - 32.0f * sy);
  for (uint16_t g : glyphs) {
    const uint16_t code = g & (uint16_t)~kTight;
    Glyph gl;
    if (glyph(code, gl)) draw_glyph(code, kern ? x - (float)(gl.left - 1) * sx : x, y, sx * squeeze, sy, rgb);
    x += glyph_step(g, kern) * sx * squeeze;
  }
}

// A static string (the stage file's): lines laid out from the pen, centred on the box when asked.
void StadiumScreen::draw_sis(const uint8_t* c, size_t n, float base_sx, float base_sy) {
  struct Item { uint16_t code; float sx, sy; uint8_t rgb[3]; bool kern; };
  std::vector<float> sxs{base_sx}, sys{base_sy};
  std::vector<std::array<uint8_t, 3>> colors{{255, 255, 255}};
  std::vector<bool> centres{false};
  bool kern = false;
  float pen_x = 0, pen_y = 0;   // pen_y: the top of the line's glyphs
  std::vector<Item> line;
  auto flush = [&]() {
    if (line.empty()) return;
    float w = 0;
    for (const Item& it : line) {
      w += (it.code == 0x1A00 ? 16.0f : glyph_step(it.code, it.kern)) * it.sx;
    }
    float x = centres.back() ? (float)kTextW * 0.5f - w * 0.5f + pen_x : pen_x;
    for (const Item& it : line) {
      Glyph g;
      if (it.code == 0x1A00 || !glyph(it.code, g)) { x += 16.0f * it.sx; continue; }
      draw_glyph(it.code, it.kern ? x - (float)(g.left - 1) * it.sx : x, pen_y, it.sx, it.sy, it.rgb);
      x += glyph_step(it.code, it.kern) * it.sx;
    }
    line.clear();
  };
  for (size_t i = 0; i < n;) {
    const uint8_t op = c[i];
    if (op >= 0x20 && i + 1 < n) {
      Item it{(uint16_t)(op << 8 | c[i + 1]), sxs.back(), sys.back(), {colors.back()[0], colors.back()[1], colors.back()[2]}, kern};
      line.push_back(it);
      i += 2;
      continue;
    }
    switch (op) {
      case 0x03: flush(); pen_y += 32.0f * sys.back(); break;
      case 0x07:
        if (i + 4 < n) { flush(); pen_x = (float)(int16_t)be16(c + i + 1); pen_y = (float)(int16_t)be16(c + i + 3); }
        break;
      case 0x0C: if (i + 3 < n) colors.push_back({c[i + 1], c[i + 2], c[i + 3]}); break;
      case 0x0D: if (colors.size() > 1) colors.pop_back(); break;
      case 0x0E:
        if (i + 4 < n) { sxs.push_back(base_sx * (float)be16(c + i + 1) / 256.0f); sys.push_back(base_sy * (float)be16(c + i + 3) / 256.0f); }
        break;
      case 0x0F: if (sxs.size() > 1) { sxs.pop_back(); sys.pop_back(); } break;
      case 0x10: flush(); centres.push_back(true); break;
      case 0x11: flush(); if (centres.size() > 1) centres.pop_back(); break;
      case 0x16: kern = true; break;
      case 0x17: kern = false; break;
      case 0x1A: line.push_back(Item{0x1A00, sxs.back(), sys.back(), {0, 0, 0}, kern}); break;
      default: break;
    }
    i += op == 0x05 ? 3 : (op == 0x06 || op == 0x07 || op == 0x0A || op == 0x0E) ? 5 : op == 0x0C ? 4 : 1;
  }
  flush();
}

const std::vector<uint8_t>* StadiumScreen::sis_string(int index) const {
  return index >= 0 && (size_t)index < strings_.size() ? &strings_[(size_t)index] : nullptr;
}

void StadiumScreen::clear_text() { std::fill(text_.begin(), text_.end(), 0.0f); }

void StadiumScreen::render_text(int32_t frame) {
  // What it would show; drawn again only when that changes.
  char key[96];
  const int gone = 59 + std::max(0, frame);   // the match clock's frames, as MatchHud::draw_timer counts them
  // The ground's name (grStadium_801D3460's strings, by the kind the stage is or turns into): the neutral one's is the
  // file's "Normal", or "Frozen" where Slippi's frozen Stadium writes that over it.
  int name_string = 8;
  if (frames_)
    for (const replay::StageEvent& e : frames_->grounds) {
      if (e.frame > frame) break;
      name_string = e.kind == 3 ? 9 : e.kind == 9 ? 0xA : e.kind == 6 ? 0xB : e.kind == 4 ? 0xC : 8;
    }
  const bool frozen = frames_ && frames_->frozen_stadium;
  std::snprintf(key, sizeof key, "%d/%d/%d/%d", mode_, mode_ == 1 && timer_ > 0 ? gone : 0, mode_ == 9 ? closeup_port_ : 0, mode_ == 1 ? name_string : 0);
  if (drawn_ == key) return;
  drawn_ = key;
  clear_text();
  static const uint8_t kBlue[3] = {0xC0, 0xC0, 0xFF}, kWhite[3] = {255, 255, 255};
  switch (mode_) {
    case 1: {   // grStadium_801D3460: the stage, the fighters, the time left
      std::vector<uint8_t> s;
      if (const auto* a = sis_string(6)) s.insert(s.end(), a->begin(), a->end());
      if (frozen) {   // in main.dol's font
        static const uint8_t kName[] = {0x10, 0x16, 0x0C, 0xC0, 0xC0, 0xFF};
        s.insert(s.end(), kName, kName + sizeof kName);
        for (uint16_t g : sjis_glyphs("Frozen")) { s.push_back((uint8_t)(g >> 8)); s.push_back((uint8_t)g); }
        static const uint8_t kNameEnd[] = {0x03, 0x11, 0x0D, 0x17};
        s.insert(s.end(), kNameEnd, kNameEnd + sizeof kNameEnd);
      } else if (const auto* a = sis_string(name_string)) {
        s.insert(s.end(), a->begin(), a->end());
      }
      if (const auto* a = sis_string(7)) s.insert(s.end(), a->begin(), a->end());
      draw_sis(s.data(), s.size(), 1.0f, 1.0f);
      std::vector<int> who;
      for (int p = 0; p < 4; ++p) if (characters_[p] >= 0 && characters_[p] < 26) who.push_back(characters_[p]);
      const float nx = 0.26f, ny = 0.625f;   // (the Japanese game's names are 0.3125 wide)
      auto name = [&](int i, float x, float y) { draw_line(sjis_glyphs(names_[(size_t)who[(size_t)i]]), x, y, nx, ny, kBlue, false, true); };
      if (who.size() == 1) name(0, 124, 70);
      else if (who.size() == 2) { name(0, 62, 70); name(1, 186, 70); }
      else if (who.size() == 3) { name(0, 62, 60); name(1, 186, 60); name(2, 124, 80); }
      else if (who.size() == 4) { name(0, 62, 60); name(1, 186, 60); name(2, 62, 80); name(3, 186, 80); }
      char t[32];
      if (timer_ > 0) {
        const int secs = std::max(0, timer_ - gone / 60), cs = timer_ < gone / 60 ? 0 : 99 - (int)(99.0f * (float)(gone % 60) / 59.0f);
        std::snprintf(t, sizeof t, "%02d:%02d %02d", secs / 60, secs % 60, cs);
      } else {
        std::snprintf(t, sizeof t, "00:00 00");
      }
      draw_line(sjis_glyphs(t), 125, 120, 0.625f, 0.625f, kBlue, false, false);
      break;
    }
    case 9: {   // grStadium_801D3A0C: a human's port, or a computer
      if (closeup_port_ >= 0 && closeup_port_ < 4 && cpu_[closeup_port_]) {
        draw_line(sjis_glyphs("Computer Player Defeated"), 125, 56, 0.42f, 1.2f, kBlue, true, false);
        break;
      }
      char t[48];
      std::snprintf(t, sizeof t, "\x82\x6F\x82\x8C\x82\x81\x82\x99\x82\x85\x82\x92 %d \x82\x63\x82\x85\x82\x86\x82\x85\x82\x81\x82\x94\x82\x85\x82\x84", closeup_port_ + 1);
      draw_line(sjis_glyphs(t), 125, 56, 0.625f, 1.5f, kBlue, true, false);
      break;
    }
    case 14: {   // grStadium_801D3BBC: who is still in, in their colours
      std::vector<int> ports;
      for (int p = 0; p < 4; ++p) {
        const replay::FighterFrame* f = frames_ ? frames_->at(p, 0, frame) : nullptr;
        if (characters_[p] >= 0 && characters_[p] < 26 && f && f->have && f->action > 0x0B) ports.push_back(p);
      }
      const int n = (int)ports.size();
      if (n < 1 || n > 4) break;
      if (const auto* a = sis_string(0x0E + n - 1)) draw_sis(a->data(), a->size(), 1.0f, 1.0f);
      float y = (float)(0x50 - 0x10 * (n - 1));
      for (int p : ports) {
        uint8_t rgb[3];
        for (int k = 0; k < 3; ++k) rgb[k] = (uint8_t)std::min(255.0f, 1.25f * (float)color_[p][k]);
        draw_line(sjis_glyphs(names_[(size_t)characters_[p]]), 125, y, 0.8f, 1.0f, rgb, true, true);
        y += 32.0f;
      }
      break;
    }
    case 10: case 11:   // grStadium_801D3F40
      if (const auto* a = sis_string(mode_ == 10 ? 0x12 : 0x13)) draw_sis(a->data(), a->size(), 1.0f, 1.0f);
      break;
    default:   // 0 and the rest: string 3, nothing (grStadium_801D4194)
      (void)kWhite;
      break;
  }
  upload_text();
}

void StadiumScreen::upload_text() {
  // RGB565 in GX's 4x4 tiles (63 tiles across: the last column padded).
  constexpr int kTilesX = (kTextW + 3) / 4, kTilesY = kTextH / 4;
  std::vector<uint8_t> out((size_t)kTilesX * kTilesY * 32, 0);
  for (int ty = 0; ty < kTilesY; ++ty)
    for (int tx = 0; tx < kTilesX; ++tx)
      for (int k = 0; k < 16; ++k) {
        const int x = tx * 4 + k % 4, y = ty * 4 + k / 4;
        uint16_t v = 0;
        if (x < kTextW) {
          const float* p = &text_[((size_t)y * kTextW + (size_t)x) * 3];
          const int r = (int)std::lround(std::clamp(p[0], 0.0f, 1.0f) * 31), g = (int)std::lround(std::clamp(p[1], 0.0f, 1.0f) * 63),
                    b = (int)std::lround(std::clamp(p[2], 0.0f, 1.0f) * 31);
          v = (uint16_t)(r << 11 | g << 5 | b);
        }
        uint8_t* d = &out[((size_t)ty * kTilesX + (size_t)tx) * 32 + (size_t)k * 2];
        d[0] = (uint8_t)(v >> 8); d[1] = (uint8_t)v;
      }
  if (canvas_) canvas_->rewrite(text_tex_.addr, out.data(), out.size());
}

}  // namespace launcher
