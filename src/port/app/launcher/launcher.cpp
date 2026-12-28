// The launcher's menu: pages of settings in the layout of Melee's main menu (the list frame on the
// left, the preview window on the right, the description box along the bottom), drawn with the
// disc's own pieces and font.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../video_choices.h"
#include "launcher.h"
#include "cosmetics_ui.h"
#include "select_preview.h"
#include "../../runtime/cosmetics_audio/library.h"
#include "../../runtime/cosmetics_audio/lists.h"
#include "../../runtime/cosmetics_audio/sfx.h"
#include "../../runtime/cosmetics_audio/stage_songs.h"
#include "store.h"
#include "downloads.h"
#include "nucleus_net.h"
#include "pictures.h"
#include "png_file.h"
#include "webp_file.h"
#include "hsd_anim.h"
#include "gx_texture.h"
#include "menu_sounds.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace launcher {

namespace {
constexpr float kPi = 3.14159265f;
// Melee's menu colours (the material colours in MnMaAll).
constexpr Color kFrame(184, 156, 230);          // list frame
constexpr Color kPreviewFrame(76, 255, 255);    // preview window
constexpr Color kPreviewArt(230, 255, 255);     // preview line art
constexpr Color kBox(179, 179, 179);            // description box
constexpr Color kCursor(255, 204, 51);          // selected row
constexpr Color kValue(255, 214, 90);           // values
constexpr Color kLabel(214, 214, 240);
constexpr Color kWhite(255, 255, 255);
constexpr Color kShadow(0, 0, 16);

// List layout (640x480 picture). Rows are 30 pixels (the frame at 1.2x) unless a page has too many
// to fit above the description box; then the rows get shorter.
constexpr float kListX = 28.0f, kListY = 62.0f, kListW = 332.0f, kScale = 1.2f;
constexpr float kWideW = 640.0f - 2.0f * kListX;   // a list page without the preview window (the AI lists)
// The wide list's columns, right edges measured from the value's right edge: delay, version.
constexpr float kColDelay = 200.0f, kColVersion = 116.0f;
constexpr float kListTop = 11.0f * kScale, kListBottom = 15.0f * kScale, kListMaxBottom = 326.0f;
constexpr float kPreviewX = 376.0f, kPreviewY = 62.0f, kPreviewW = 240.0f, kPreviewH = 206.0f;
constexpr float kBoxX = 18.0f, kBoxY = 346.0f, kBoxW = 604.0f, kBoxH = 128.0f;
// Inside the description box (the game's 176x120 panel; corners at their own size): the border along
// the left half's top, under the striped tab, ends 36 lines down, the sides are 12 wide and the bottom
// border starts 18 lines from the bottom.
constexpr float kBoxTextLeft = 20.0f, kBoxTextRight = 18.0f, kBoxTextTop = 26.0f, kBoxHintBottom = 24.0f;

constexpr int kMaxRows = 10;   // longer pages scroll
float row_height(size_t rows) {
  rows = std::min<size_t>(rows, kMaxRows);
  return std::min(25.0f * kScale, (kListMaxBottom - kListY - kListTop - kListBottom) / (float)std::max<size_t>(rows, 1));
}
float row_top(int i, size_t rows) { return kListY + kListTop + row_height(rows) * (float)i; }

// The replay browser (the replay list): the match in a 4:3 window at the top, the description on its
// left, the players on its right, and the replays below in a wide list (stage, players with their
// stock icons, date, length), like the AI download list.
constexpr float kBrowserWinX = 340.0f, kBrowserWinY = 62.0f, kBrowserWinW = 272.0f, kBrowserWinH = 204.0f;
constexpr float kFilterX0 = kListX, kFilterX1 = kBrowserWinX - 12.0f;   // the filter panel, left of the match
constexpr int kFilterRows = 9;     // Character, Against, Stage, Player, Result, Type, Starred, Sort, Reset
constexpr int kDropRows = 9;       // a filter's values shown at once
const char* const kFilterNames[kFilterRows] = {"Character", "Against", "Stage", "Player", "Result", "Type", "Starred", "Sort", "Reset filters"};
constexpr float kBrowserListY = 288.0f, kBrowserListBottom = 472.0f;
constexpr int kBrowserRows = 8;   // smaller text than the other lists, to show more replays
constexpr float kBrowserColDate = 78.0f;   // the date's right edge, left of the length
// Where a page's list is: its sides, its top, how far down it may reach and how many rows it shows.
struct ListGeo { float x0, x1, top, bottom; int rows; bool fixed = false; };   // fixed: rows always that tall, frame always that long
ListGeo list_geo(bool wide, bool browser) {
  if (browser) return {kListX, kListX + kWideW, kBrowserListY, kBrowserListBottom, kBrowserRows, true};
  return {kListX, kListX + (wide ? kWideW : kListW), kListY, kListMaxBottom, kMaxRows};
}
float geo_row_height(const ListGeo& g, size_t rows) {
  rows = g.fixed ? (size_t)g.rows : std::min<size_t>(rows, (size_t)g.rows);
  return std::min(25.0f * kScale, (g.bottom - g.top - kListTop - kListBottom) / (float)std::max<size_t>(rows, 1));
}
float geo_row_top(const ListGeo& g, int i, size_t rows) { return g.top + kListTop + geo_row_height(g, rows) * (float)i; }
// gm_80168B34: a character's place in the stock icons' texture animation (external id, the fighter
// it is now for Zelda and Sheik, costume). As MatchHud's.
int stock_icon_index(int ckind, int now_kind, int costume) {
  if (ckind < 0) return -1;
  if (ckind == 0x1D) return 58;
  if (ckind == 0x1B || ckind == 0x1C) return 26;
  if (ckind == 0x1A) return 28;
  if (ckind == 0x1E) return 27;
  if (ckind == 0x1F) return 59;
  int base = ckind;
  if (ckind == 0x12 || ckind == 0x13) base = now_kind == 7 ? 0x19 : 0x12;
  else if (ckind == 0x20) base = 0x0E;
  else if (ckind > 0x13) base = ckind - 1;
  if (ckind < 26 && costume >= CosmeticsUi::costumes(ckind)) costume = 0;   // an added costume: neutral, as who doesn't have it sees it
  return base + costume * 30;
}

// A colour per Main Menu row. The frame is lit by `light` (Melee lights its menu frame with the item's
// colour: lights 0 and 2, the other two grey) and the preview window takes `panel` (a konst colour).
// Play, Replays, Online, Video and CRT are Melee's own five (1-P Mode, Trophies, VS. Mode, Options,
// Data); the other five were added at the same strength.
struct Theme { const char* key; Color light, panel; };
constexpr Theme kThemes[] = {
    {"play", Color(90, 115, 255), Color(76, 255, 255)},     {"replays", Color(14, 210, 65), Color(127, 255, 127)},
    {"online", Color(255, 90, 65), Color(255, 152, 152)},   {"game", Color(255, 150, 20), Color(255, 205, 130)},
    {"controls", Color(20, 200, 235), Color(150, 245, 255)}, {"video", Color(240, 200, 90), Color(255, 229, 76)},
    {"audio", Color(245, 60, 175), Color(255, 150, 215)},   {"crt", Color(155, 65, 255), Color(203, 127, 229)},
    {"disc", Color(160, 235, 30), Color(215, 255, 140)},    {"quit", Color(205, 205, 225), Color(240, 240, 250)},
};
// The replay page's tabs: Overview, Technique, Inputs, Timeline.
constexpr Color kTabColors[4] = {Color(90, 115, 255), Color(240, 200, 90), Color(245, 60, 175), Color(14, 210, 65)};
// Melee's timings, in seconds at 60 frames a second.
constexpr float kFade = 15.0f / 60.0f;         // the frame's colour to a new row's
constexpr float kTurn = 14.0f / 60.0f;         // a page change
constexpr float kWipe = 9.0f / 60.0f;          // the title's wipe
constexpr float kRipple = 96.0f / 60.0f;       // the ripple into the cursor's cap: shrinks for 57 of every 96 frames
constexpr float kRippleIn = 57.0f / 60.0f;
constexpr float kPulse = 100.0f / 60.0f;       // the cap's glow, alpha 25..203
bool same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
Color scaled(Color c, float k) { return Color((uint8_t)std::min(255.0f, c.r * k), (uint8_t)std::min(255.0f, c.g * k), (uint8_t)std::min(255.0f, c.b * k), c.a); }
float smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
// A point along a Catmull-Rom curve through `p` (x, y, scale) at t in 0..1.
void along(const float (*p)[3], int n, float t, float out[3]) {
  const float s = std::clamp(t, 0.0f, 1.0f) * (float)(n - 1);
  const int i = std::min((int)s, n - 2);
  const float u = s - (float)i;
  auto q = [&](int k) { return p[std::clamp(k, 0, n - 1)]; };
  const float *a = q(i - 1), *b = q(i), *c = q(i + 1), *d = q(i + 2);
  for (int j = 0; j < 3; ++j)
    out[j] = 0.5f * (2 * b[j] + (-a[j] + c[j]) * u + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * u * u + (-a[j] + 3 * b[j] - 3 * c[j] + d[j]) * u * u * u);
}
// The drum (Melee's 14-frame change, measured from its menus): a row leaving falls below the list and
// slides into the preview window; a row arriving comes out of it, over the top, into its place.
void drum(float x, float y, bool leaving, float k, float out[3]) {
  const float cx = kPreviewX + kPreviewW * 0.5f, cy = kPreviewY + kPreviewH * 0.5f;
  if (leaving) {
    const float p[5][3] = {{x, y, 1}, {x - 10, y + 110, 0.8f}, {220, 450, 0.35f}, {440, 250, 0.2f}, {cx, cy, 0.12f}};
    along(p, 5, k, out);
  } else {
    const float p[5][3] = {{cx, cy, 0.12f}, {560, 40, 0.25f}, {470, -30, 0.45f}, {x + 40, y - 50, 0.85f}, {x, y, 1}};
    along(p, 5, k, out);
  }
}

// ---- Shapes for the menu's look (the redesign): rounded frames with a glow, Melee's slanted plates
// and tabs, rings. Everything is quads; a triangle is a quad with its last corner doubled.
struct Pt { float x, y; };
void tri(Canvas& c, Pt a, Pt b, Pt d, Color ca, Color cb, Color cd, Blend blend = Blend::Solid) {
  const Vertex2D v[4] = {{a.x, a.y, 0, 0, ca}, {b.x, b.y, 0, 0, cb}, {d.x, d.y, 0, 0, cd}, {d.x, d.y, 0, 0, cd}};
  c.quad(v, nullptr, blend);
}
// A rounded rectangle's outline as points, clockwise from the top left corner's start.
std::vector<Pt> rounded(float x0, float y0, float x1, float y1, float r, int seg = 6) {
  r = std::max(0.0f, std::min(r, std::min(x1 - x0, y1 - y0) * 0.5f));
  std::vector<Pt> p;
  const float cx[4] = {x0 + r, x1 - r, x1 - r, x0 + r}, cy[4] = {y0 + r, y0 + r, y1 - r, y1 - r};
  for (int k = 0; k < 4; ++k)
    for (int i = 0; i <= seg; ++i) {
      const float a = kPi * (1.0f + 0.5f * (float)k) + 0.5f * kPi * (float)i / (float)seg;
      p.push_back({cx[k] + std::cos(a) * r, cy[k] + std::sin(a) * r});
    }
  return p;
}
// A convex shape filled, its colour going from `top` at y0 to `bottom` at y1.
void fill(Canvas& c, const std::vector<Pt>& p, Color top, Color bottom, float y0, float y1, Blend blend = Blend::Solid) {
  if (p.size() < 3) return;
  Pt m{0, 0};
  for (const Pt& q : p) { m.x += q.x; m.y += q.y; }
  m.x /= (float)p.size(); m.y /= (float)p.size();
  auto col = [&](float y) { return mix(top, bottom, y1 > y0 ? std::clamp((y - y0) / (y1 - y0), 0.0f, 1.0f) : 0.0f); };
  for (size_t i = 0; i < p.size(); ++i) {
    const Pt a = p[i], b = p[(i + 1) % p.size()];
    tri(c, m, a, b, col(m.y), col(a.y), col(b.y), blend);
  }
}
// The band between two outlines with as many points (a rounded frame's edge, a glow).
void band(Canvas& c, const std::vector<Pt>& in, const std::vector<Pt>& out, Color ci, Color co, Blend blend = Blend::Solid) {
  const size_t n = std::min(in.size(), out.size());
  for (size_t i = 0; i < n; ++i) {
    const size_t j = (i + 1) % n;
    const Vertex2D v[4] = {{in[i].x, in[i].y, 0, 0, ci}, {out[i].x, out[i].y, 0, 0, co}, {out[j].x, out[j].y, 0, 0, co}, {in[j].x, in[j].y, 0, 0, ci}};
    c.quad(v, nullptr, blend);
  }
}
// A rounded frame: its edge `w` wide in `col`, a soft glow of the same colour outside it, a thin
// lighter line inside, and the inside filled.
void frame_box(Canvas& c, float x0, float y0, float x1, float y1, float r, float w, Color col, Color inside, float glow = 12.0f) {
  if (inside.a) fill(c, rounded(x0, y0, x1, y1, r), inside, inside, y0, y1);
  if (glow > 0) {
    const auto a = rounded(x0 - w * 0.5f, y0 - w * 0.5f, x1 + w * 0.5f, y1 + w * 0.5f, r + w * 0.5f);
    const auto b = rounded(x0 - w * 0.5f - glow, y0 - w * 0.5f - glow, x1 + w * 0.5f + glow, y1 + w * 0.5f + glow, r + w * 0.5f + glow);
    band(c, a, b, col.alpha(0.45f), col.alpha(0.0f), Blend::Glow);
  }
  band(c, rounded(x0 + w * 0.5f, y0 + w * 0.5f, x1 - w * 0.5f, y1 - w * 0.5f, std::max(0.0f, r - w * 0.5f)),
       rounded(x0 - w * 0.5f, y0 - w * 0.5f, x1 + w * 0.5f, y1 + w * 0.5f, r + w * 0.5f), col, col);
  const float in = w * 0.5f + 5.0f;
  band(c, rounded(x0 + in, y0 + in, x1 - in, y1 - in, std::max(0.0f, r - in)),
       rounded(x0 + in - 1.5f, y0 + in - 1.5f, x1 - in + 1.5f, y1 - in + 1.5f, std::max(0.0f, r - in + 1.5f)),
       mix(col, Color(255, 255, 255), 0.45f).alpha(0.6f), mix(col, Color(255, 255, 255), 0.45f).alpha(0.6f));
}
// Only a frame's edge (as frame_box draws it), to lay over what fills the frame.
void frame_edge(Canvas& c, float x0, float y0, float x1, float y1, float r, float w, Color col) {
  band(c, rounded(x0 + w * 0.5f, y0 + w * 0.5f, x1 - w * 0.5f, y1 - w * 0.5f, std::max(0.0f, r - w * 0.5f)),
       rounded(x0 - w * 0.5f, y0 - w * 0.5f, x1 + w * 0.5f, y1 + w * 0.5f, r + w * 0.5f), col, col);
}
// A ring (`w` wide) and a disc.
void ring(Canvas& c, float cx, float cy, float r, float w, Color col, Blend blend = Blend::Solid) {
  constexpr int kSeg = 28;
  for (int i = 0; i < kSeg; ++i) {
    const float a0 = 2 * kPi * (float)i / kSeg, a1 = 2 * kPi * (float)(i + 1) / kSeg;
    const float ri = std::max(0.0f, r - w * 0.5f), ro = r + w * 0.5f;
    const Vertex2D v[4] = {{cx + std::cos(a0) * ri, cy + std::sin(a0) * ri, 0, 0, col}, {cx + std::cos(a0) * ro, cy + std::sin(a0) * ro, 0, 0, col},
                           {cx + std::cos(a1) * ro, cy + std::sin(a1) * ro, 0, 0, col}, {cx + std::cos(a1) * ri, cy + std::sin(a1) * ri, 0, 0, col}};
    c.quad(v, nullptr, blend);
  }
}
void disc(Canvas& c, float cx, float cy, float r, Color col) {
  constexpr int kSeg = 24;
  for (int i = 0; i < kSeg; ++i) {
    const float a0 = 2 * kPi * (float)i / kSeg, a1 = 2 * kPi * (float)(i + 1) / kSeg;
    tri(c, {cx, cy}, {cx + std::cos(a0) * r, cy + std::sin(a0) * r}, {cx + std::cos(a1) * r, cy + std::sin(a1) * r}, col, col, col);
  }
}
// A line `w` wide.
void line(Canvas& c, Pt a, Pt b, float w, Color col) {
  const float dx = b.x - a.x, dy = b.y - a.y, l = std::max(1e-4f, std::sqrt(dx * dx + dy * dy));
  const float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
  const Vertex2D v[4] = {{a.x + nx, a.y + ny, 0, 0, col}, {b.x + nx, b.y + ny, 0, 0, col}, {b.x - nx, b.y - ny, 0, 0, col}, {a.x - nx, a.y - ny, 0, 0, col}};
  c.quad(v, nullptr, Blend::Solid);
}
// A bar leaning right (Melee's tabs and stripes): its top `lean` to the right of its bottom.
void slant(Canvas& c, float x0, float y0, float x1, float y1, float lean, Color col) {
  const Vertex2D v[4] = {{x0 + lean, y0, 0, 0, col}, {x1, y0, 0, 0, col}, {x1 - lean, y1, 0, 0, col}, {x0, y1, 0, 0, col}};
  c.quad(v, nullptr, Blend::Solid);
}
// The striped tab: a bar in the colour, faint, with four solid stripes at its start.
void striped_tab(Canvas& c, float x0, float y0, float x1, float y1, Color col, float alpha = 0.25f) {
  slant(c, x0, y0, x1, y1, 14.0f, col.alpha(alpha));
  for (int i = 0; i < 4; ++i) slant(c, x0 + 10 + i * 11.0f, y0 + 1, x0 + 20 + i * 11.0f, y1 - 1, 10.0f, col);
}
// A small arrow pointing left or right.
void arrow(Canvas& c, float x, float cy, float h, bool right, Color col) {
  const float w = h * 0.7f;
  if (right) tri(c, {x, cy - h * 0.5f}, {x + w, cy}, {x, cy + h * 0.5f}, col, col, col);
  else tri(c, {x + w, cy - h * 0.5f}, {x + w, cy + h * 0.5f}, {x, cy}, col, col, col);
}

// The chevron (›) on rows that open a page: two thick strokes meeting at a point, with a dark
// edge under it when it sits on the dark list.
// A replay's key for the stars: its file name.
std::string replay_key(const std::string& path) {
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}
// A five-pointed star (a starred replay).
void star(Canvas& c, float cx, float cy, float r, Color col) {
  Pt pts[10];
  for (int i = 0; i < 10; ++i) {
    const float a = -kPi * 0.5f + kPi * (float)i / 5.0f, rr = i % 2 ? r * 0.45f : r;
    pts[i] = {cx + std::cos(a) * rr, cy + std::sin(a) * rr};
  }
  for (int i = 0; i < 10; ++i) tri(c, {cx, cy}, pts[i], pts[(i + 1) % 10], col, col, col);
}
void chevron(Canvas& c, float x, float cy, float h, Color col, bool edge) {
  const float w = h * 0.45f, t = std::max(2.5f, h * 0.2f);
  auto draw = [&](float ox, float oy, float th, Color k) {
    line(c, {x + ox, cy - h * 0.5f + oy}, {x + w + ox, cy + oy}, th, k);
    line(c, {x + w + ox, cy + oy}, {x + ox, cy + h * 0.5f + oy}, th, k);
    disc(c, x + w + ox, cy + oy, th * 0.5f, k);
  };
  if (edge) draw(0, 0, t + 3.0f, Color(0, 0, 16, 230));
  draw(0, 0, t, col);
}

}  // namespace

// ---------------------------------------------------------------- input repeat
Buttons ButtonRepeat::update(const Buttons& held, double dt) {
  Buttons out;
  // Presses count once.
  out.a = held.a && !last_.a;
  out.b = held.b && !last_.b;
  out.start = held.start && !last_.start;
  out.l = held.l && !last_.l;
  out.r = held.r && !last_.r;
  out.x = held.x && !last_.x;
  out.y = held.y && !last_.y;
  out.z = held.z && !last_.z;
  out.c_up = held.c_up && !last_.c_up;
  out.c_down = held.c_down && !last_.c_down;
  // Directions count when pressed, then again after 0.35 s and every 0.07 s while held. With L or R
  // held, as in Melee's menus, they repeat sooner and faster (lists scroll quickly).
  const bool fast = held.l || held.r || (held.pad & 0x0060) != 0;
  const double first = fast ? 0.18 : 0.35, every = fast ? 0.025 : 0.07;
  const bool now[6] = {held.up, held.down, held.left, held.right, held.c_left, held.c_right};
  const bool before[6] = {last_.up, last_.down, last_.left, last_.right, last_.c_left, last_.c_right};
  bool fire[6] = {};
  for (int i = 0; i < 6; ++i) {
    if (!now[i]) { held_for_[i] = 0; continue; }
    if (!before[i]) { fire[i] = true; held_for_[i] = 0; next_repeat_[i] = first; continue; }
    held_for_[i] += dt;
    if (next_repeat_[i] > held_for_[i] + first) next_repeat_[i] = held_for_[i] + every;   // L or R pressed while held
    if (held_for_[i] >= next_repeat_[i]) { fire[i] = true; next_repeat_[i] += every; }
  }
  out.up = fire[0]; out.down = fire[1]; out.left = fire[2]; out.right = fire[3];
  out.c_left = fire[4]; out.c_right = fire[5];
  out.stick_c[0] = held.stick_c[0]; out.stick_c[1] = held.stick_c[1];
  out.any = held.any || held.up || held.down || held.left || held.right || held.a || held.b || held.start || held.pad;
  out.pad = held.pad;
  out.escape = held.escape;
  out.typed = held.typed;   // already once per press (the host reads the keys' edges)
  out.paste = held.paste;
  for (int i = 0; i < 4; ++i) out.ctrl[i] = held.ctrl[i];   // held, not pressed: the lobby's screens take their own edges
  out.ctrl_on = held.ctrl_on;
  last_ = held;
  return out;
}

// ---------------------------------------------------------------- settings snapshots
// A folder's whole path ("replays" is beside the program), and a path as the menu writes it: at most `most` letters, cut from the
// front, with / between the folders (Melee's font has no backslash).
std::string full_path(const std::string& path) {
  if (path.empty()) return path;
  std::error_code ec;
  const std::filesystem::path p = std::filesystem::absolute(std::filesystem::u8path(path), ec);
  std::string s = ec ? path : p.lexically_normal().u8string();
  while (s.size() > 3 && (s.back() == '\\' || s.back() == '/')) s.pop_back();
  return s;
}
std::string short_path(std::string path, size_t most = 44) {
  for (char& ch : path) if (ch == '\\') ch = '/';
  if (path.size() <= most) return path;
  size_t at = path.size() - (most - 3);
  while (at < path.size() && ((unsigned char)path[at] & 0xC0) == 0x80) ++at;   // not inside a letter
  const size_t slash = path.find('/', at);
  if (slash != std::string::npos && slash + 1 < path.size()) at = slash;       // from a folder's start when one fits
  return "..." + path.substr(at);
}

std::string restart_key(const app::Settings& s) {
  const gx::RenderOptions& v = s.video;
  std::ostringstream o;
  o << (int)v.api << ' ' << v.fullscreen << ' ' << v.exclusive_fullscreen << ' ' << v.window_w << 'x' << v.window_h << ' '
    << v.vsync << ' ' << v.efb_scale << ' ' << (int)v.aspect << ' ' << v.widescreen << ' ' << v.msaa << ' ' << v.anisotropy << ' ' << v.shader_mode
    << ' ' << s.iso << ' ' << s.display_pacing << ' ' << s.vrr_frame_delay
    << " beam " << v.beam_sim << ' ' << v.beam_gain_pct << ' ' << v.beam_gamma << ' ' << v.beam_scan << ' ' << v.beam_pos_pct << ' ' << v.beam_timing << ' ' << v.beam_lcd;
  const app::CrtSettings& c = s.crt;
  o << " crt " << c.enabled << ' ' << c.interlaced << ' ' << c.display << ' ' << c.monitor << ' ' << c.super_width << ' '
    << c.h_size << ' ' << c.h_shift << ' ' << c.v_shift << ' ' << c.output << ' ' << c.mister_host << ' ' << c.mister_lz4;   // the hidden lines, flip wait and budget apply live
  return o.str();
}

std::string settings_key(const app::Settings& s) {
  std::ostringstream o;
  o << restart_key(s) << ' ' << s.video.audio_mode << ' ' << s.video.audio_buffer_ms << ' ' << s.video.audio_device << ' ' << s.volume << ' ' << s.music << ' ' << s.delay << ' ' << s.chat << ' ' << s.spectator << ' ' << s.input_suggestions << s.variable_delay << s.early_inputs << s.auto_delay << s.ping_display << ' ' << s.offline_delay << ' ' << s.menu_buttons << ' '
    << s.ai_models[0] << '|' << s.ai_models[1] << '|' << s.ai_models[2] << '|' << s.ai_models[3] << '|' << s.ai_names[0] << '|' << s.ai_names[1] << '|' << s.ai_names[2] << '|' << s.ai_names[3] << ' '
    << s.clip_buttons << s.menu_buttons_on << s.clip_buttons_on << ' ' << s.replay_audio << ' ' << s.replay_dir << '|' << s.slippi_replays << s.timeline_simple << ' '
    << s.rumble << ' ' << s.background_input << ' ' << s.pal_stock_icons << ' ' << s.no_screen_shake << ' ' << s.lagless_fod << ' '
    << s.other_skins << s.freeze_fd << s.center_2p_hud << s.flash_red_lcancel << s.friendly_indicators << ' '
    << s.engine;
  const app::CrtSettings& c = s.crt;
  o << ' ' << c.top_overscan << ' ' << c.bottom_overscan << ' ' << c.flip_delay << ' ' << c.quantile << ' ' << c.online_reserve;
  for (const auto& kv : s.controls) o << ' ' << kv.first << '=' << kv.second;
  return o.str();
}

// ---------------------------------------------------------------- pages
struct Menu::Item {
  enum Kind { Link, Action, Choice } kind = Action;
  std::string label, description;
  int link = -1;                                  // Link: the page
  std::function<Outcome()> act;                   // Action
  std::vector<std::string> choices;               // Choice: what each value is called
  std::function<int()> get;                       // Choice: the current value's index
  std::function<void(int)> set;                   // Choice: picks a value by index
  std::function<std::string()> value;             // Action: a value to show (the disc's name)
  std::function<std::string()> describe;          // a description that changes (overrides description)
  std::function<std::string()> label_fn;          // a label that changes (overrides label when drawn: Sign in / Sign out)
  std::function<void()> refresh;                  // Choice: rebuilds `choices` from the settings (Window size follows the aspect)
  int bind_action = -1;                           // Buttons page: the action this row binds
  uint16_t* combo = nullptr;                      // a button combination: A records a new one, left/right turn it Off and on
  bool combo_menu = false;                        // the menu's: not a single button the game uses
  std::vector<std::string> cols;                  // a wide page's columns before the value (delay, version)
  std::function<std::string()> locked;            // non-empty: set by something else (CRT mode), shown greyed with this value
  bool needs_restart = false;                     // in-game menu: changing it needs the program started again, so it can't be
  bool on_resume = false;                         // in-game menu: the renderer or CRT mode made again on resume (main.cpp)
  std::function<std::string()> scene;             // the preview scene this row shows (Environment::preview_scene)
  // A replay's row: a stage tag in its colour, then the two sides with a crown before the winner's.
  std::string chip, left, right;
  Color chip_color;
  int crown = -1;                                 // 0 left, 1 right
  std::string theme;                              // a Main Menu row: its colour's key in kThemes
  int replay = -1;                                // a replay's row: its index in replays_
  std::string lock_value() const {
    if (locked) { std::string l = locked(); if (!l.empty()) return l; }
    if (needs_restart) {
      if (kind == Choice && get) { const int i = get(); return i >= 0 && i < (int)choices.size() ? choices[i] : "?"; }
      if (value) { std::string v = value(); return v.empty() ? "-" : v; }
      return "-";
    }
    return {};
  }
  std::string current() const {
    if (const std::string l = lock_value(); !l.empty()) return l;
    if (combo) return app::menu_buttons_label(*combo);
    if (kind == Choice && get) { const int i = get(); return i >= 0 && i < (int)choices.size() ? choices[i] : "?"; }
    if (value) return value();
    return {};
  }
};

struct Menu::Page {
  std::string name, title;
  const Texture* preview = nullptr;
  std::vector<Item> items;
  int cursor = 0, parent = -1, scroll = 0;
  bool buttons = false;             // the Buttons page: rebuilt for its port each time it opens
  bool wide = false;                // the list fills the screen (no preview window); rows have columns
  std::vector<std::string> headers; // wide: the columns' titles (delay, version, the value's)
  uint64_t built = 0;               // the AI pages: the model list's generation the rows show
  std::string built_model;          // the AI page: the model its "Plays like" names come from
};

int Menu::visible_rows(const Page& p) const { return std::min((int)p.items.size(), browser(p) ? kBrowserRows : kMaxRows); }
bool Menu::browser(const Page& p) const { return replays_page_ >= 0 && &p == pages_[replays_page_].get() && !env_.live; }

Menu::Menu(app::Settings& settings, Environment env) : settings_(settings), env_(std::move(env)) {
  build_pages();
  if (env_.in_game) mark_restart_items();
}

// In-game: only the disc and the engine need the program started again. The rows whose change
// needs the renderer, the window or CRT mode made again (found by trying another
// value of each and putting the settings back) can be changed: main.cpp makes those again when the
// menu closes, so they are marked to say so. The Controls pages are left out: their rows change the
// input system directly.
void Menu::mark_restart_items() {
  const std::string before = restart_key(settings_);
  for (auto& page : pages_) {
    if (page->name == "controls" || page->buttons) continue;
    for (Item& it : page->items) {
      if (it.kind == Item::Action && it.label == "Disc image") { it.needs_restart = true; continue; }
      if (it.kind == Item::Action && it.label == "MiSTer") { it.on_resume = true; continue; }
      if (it.kind == Item::Choice && it.label == "Engine") { it.needs_restart = true; continue; }   // chosen before the game starts
      if (it.kind != Item::Choice || !it.get || !it.set || it.choices.size() < 2 || it.link >= 0) continue;
      const app::Settings saved = settings_;
      const int now = it.get();
      for (int k = 0; k < (int)it.choices.size() && !it.on_resume; ++k) {
        if (k == now) continue;
        it.set(k);
        it.on_resume = restart_key(settings_) != before;
        settings_ = saved;
      }
    }
  }
  for (auto& page : pages_) for (Item& it : page->items) if (it.refresh) it.refresh();   // lists the tries above changed
  // CRT rows take effect live as they are set: put frame delay back on the real values.
  if (env_.tear.apply) env_.tear.apply();
}
Menu::~Menu() = default;

void Menu::build_pages() {
  pages_.clear();
  auto page = [&](const char* name, const char* title, const Texture* preview, int parent) {
    pages_.push_back(std::make_unique<Page>());
    Page& p = *pages_.back();
    p.name = name; p.title = title; p.preview = preview; p.parent = parent;
    return (int)pages_.size() - 1;
  };
  const int main = page("main", "Main Menu", &art_.preview_play, -1);
  const int video = page("video", "Video", &art_.preview_video, main);
  const int motion = page("motion", "Motion clarity", &art_.preview_video, video);   // Video > Motion clarity
  const int audio = page("audio", "Audio", &art_.preview_audio, main);
  const int online = page("online", "Online", &art_.preview_online, main);
  const int yougame = env_.yougame.sign_in ? page("yougame", "YouGame", &art_.preview_online, online) : -1;
  // The YouGame lobby (lobby_screen.cpp): opened by the game's Online > Lobby row, never from a list.
  lobby_page_ = env_.lobby.view ? page("lobby", "Lobby", &art_.preview_online, main) : -1;
  if (lobby_page_ >= 0 && !lobby_) lobby_ = std::make_unique<LobbyUi>();
  const int game = page("game", "Game", &art_.preview_game, main);
  const int codes = page("codes", "Codes", &art_.preview_game, game);
  pages_[codes]->wide = !env_.live;   // over the running game: the preview window shows what a code does
  code_sets_ = env_.code_ini ? compiled_code_sets(env_.code_ini()) : std::vector<CodeSet>{};
  code_list_page_ = page("code_list", "Codes", &art_.preview_game, codes);
  pages_[code_list_page_]->wide = true;
  const bool has_controls = (bool)env_.controls.source;
  const int controls = has_controls ? page("controls", "Controls", &art_.preview_controls, main) : -1;
  const int buttons = has_controls ? page("buttons", "Buttons", &art_.preview_controls, controls) : -1;
  if (has_controls) pages_[buttons]->buttons = true;
  const int crt = env_.crt_available ? page("crt", "CRT", &art_.preview_video, main) : -1;
  const int disc = page("disc", "Disc", &art_.preview_disc, main);
  const bool has_replays = (bool)env_.replays.scan;
  // Replays: a page of its own with Browse (the replay browser) and Settings (clip buttons, sound).
  replays_menu_page_ = has_replays ? page("replays_menu", "Replays", &art_.preview_game, main) : -1;
  replays_page_ = has_replays ? page("replays", "Browse", &art_.preview_game, replays_menu_page_) : -1;
  replay_settings_page_ = has_replays ? page("replay_settings", "Replay settings", &art_.preview_game, replays_menu_page_) : -1;
  folder_page_ = has_replays && env_.replays.set_folder ? page("replay_folder", "Replay folder", &art_.preview_game, replay_settings_page_) : -1;
  if (folder_page_ >= 0) pages_[folder_page_]->wide = true;   // folders' names are long
  replay_page_ = has_replays ? page("replay", "Replay", &art_.preview_game, replays_page_) : -1;
  // Cosmetics: opened by the game's Data > Cosmetics row, never from a list (kept together: cosmetics_page).
  if (env_.disc_file) {
    cos_page_ = page("cosmetics", "Cosmetics", &art_.preview_game, main);
    cos_fighters_page_ = page("cosmetics_fighters", "Fighters", &art_.preview_game, cos_page_);
    cos_stages_page_ = page("cosmetics_stages", "Stages", &art_.preview_game, cos_page_);
    cos_select_page_ = page("cosmetics_select", "Character select", &art_.preview_game, cos_page_);
    cos_skins_page_ = page("cosmetics_skins", "Skins", &art_.preview_game, cos_fighters_page_);
    cos_skin_page_ = page("cosmetics_skin", "Skin", &art_.preview_game, cos_skins_page_);
    cos_edit_page_ = page("cosmetics_edit", "Edit", &art_.preview_game, cos_skins_page_);
    FighterFiles files;
    files.disc_file = env_.disc_file;
    files.dol_read = env_.dol_read;
    select_preview_ = std::make_unique<SelectPreview>(files);
    select_tab_ = settings_.css_style;
    cosmetics_ = std::make_unique<CosmeticsUi>(std::move(files));
    // Cosmetics > Audio (audio_pages.inc): after Cosmetics' own pages, which cosmetics_page() takes as one run.
    if (env_.audio.play) {
      aud_page_ = page("audio", "Audio", &art_.preview_game, cos_page_);
      aud_music_page_ = page("audio_music", "Music", &art_.preview_game, aud_page_);
      aud_songs_page_ = page("audio_songs", "My songs", &art_.preview_game, aud_music_page_);
      aud_song_page_ = page("audio_song", "Song", &art_.preview_game, aud_songs_page_);
      aud_loop_page_ = page("audio_loop", "Loop", &art_.preview_game, aud_song_page_);
      aud_stages_page_ = page("audio_stages", "Stages", &art_.preview_game, aud_music_page_);
      aud_series_page_ = page("audio_series", "Series", &art_.preview_game, aud_music_page_);
      aud_fighters_page_ = page("audio_fighters", "Fighters", &art_.preview_game, aud_music_page_);
      aud_sfx_page_ = page("audio_sfx", "Sound effects", &art_.preview_game, aud_page_);
      aud_sfx_fighters_page_ = page("audio_sfx_fighters", "Fighters", &art_.preview_game, aud_sfx_page_);
      aud_sfx_list_page_ = page("audio_sfx_list", "Sounds", &art_.preview_game, aud_sfx_page_);
      aud_sfx_sound_page_ = page("audio_sfx_sound", "Sound", &art_.preview_game, aud_sfx_list_page_);
      aud_fighter_page_ = page("audio_fighter", "Fighter", &art_.preview_game, aud_fighters_page_);
      aud_list_page_ = page("audio_list", "List", &art_.preview_game, aud_stages_page_);
    }
    if (env_.nucleus) nuc_page_ = page("nucleus", "SSBM Nucleus", &art_.preview_game, cos_page_);   // nucleus_pages.inc
    for (int i = cos_page_; i < cos_edit_page_; ++i) build_cosmetics_page(*pages_[i], i);
    for (int i = aud_page_; i >= 0 && i <= aud_list_page_; ++i) build_audio_page(*pages_[i], i);
  }
  const bool has_ai = (bool)env_.ai.models;
  ai_page_ = has_ai ? page("ai", "AI", &art_.preview_game, game) : -1;
  downloads_page_ = has_ai ? page("ai_downloads", "Downloads", &art_.preview_game, ai_page_) : -1;
  mine_page_ = has_ai ? page("ai_mine", "Your AIs", &art_.preview_game, ai_page_) : -1;
  if (has_ai) {
    pages_[downloads_page_]->wide = pages_[mine_page_]->wide = true;
    pages_[downloads_page_]->headers = {"Delay", "Version", "Size"};
    pages_[mine_page_]->headers = {"Delay", "Version", ""};
  }

  auto link = [](const char* label, const char* description, int to) {
    Item i; i.kind = Item::Link; i.label = label; i.description = description; i.link = to; return i;
  };
  auto action = [](const char* label, const char* description, std::function<Outcome()> act) {
    Item i; i.kind = Item::Action; i.label = label; i.description = description; i.act = std::move(act); return i;
  };
  auto choice = [](const char* label, const char* description, std::vector<std::string> names,
                   std::function<int()> get, std::function<void(int)> set) {
    Item i; i.kind = Item::Choice; i.label = label; i.description = description; i.choices = std::move(names);
    i.get = std::move(get); i.set = std::move(set); return i;
  };
  auto toggle = [&](const char* label, const char* description, bool* v, bool invert = false) {
    return choice(label, description, {"Off", "On"}, [v, invert] { return (*v != invert) ? 1 : 0; },
                  [v, invert](int i) { *v = (i == 1) != invert; });
  };
  // A button combination: A records one (Menu::update), left and right turn it Off and back on.
  auto combo_row = [this](const char* label, const char* description, uint16_t* v, bool menu) {
    const uint16_t fallback = menu ? app::kDefaultMenuButtons : app::kDefaultClipButtons;
    Item i;
    i.kind = Item::Choice;
    i.label = label;
    i.description = description;
    i.choices = {"On", "Off"};
    i.combo = v;
    i.combo_menu = menu;
    i.get = [v] { return *v ? 0 : 1; };
    i.set = [this, v, fallback](int k) {
      if (k == 1) { if (*v) combo_last_[v] = *v; *v = 0; return; }
      if (!*v) { auto it = combo_last_.find(v); *v = it != combo_last_.end() && it->second ? it->second : fallback; }
    };
    return i;
  };
  auto range = [&](const char* label, const char* description, int* v, int lo, int hi, int step, const char* unit) {
    std::vector<std::string> names;
    for (int n = lo; n <= hi; n += step) names.push_back(std::to_string(n) + unit);
    return choice(label, description, std::move(names),
                  [v, lo, step] { return (*v - lo + step / 2) / step; }, [v, lo, step](int i) { *v = lo + i * step; });
  };

  app::Settings& s = settings_;
  gx::RenderOptions& v = s.video;

  // ---- main
  {
    Page& p = *pages_[main];
    auto themed = [](Item i, const char* key) { i.theme = key; return i; };
    if (env_.in_game)
      p.items.push_back(themed(action("Resume", "Back to the game. B or START does the same.", [] { return Outcome::Play; }), "play"));
    else if (env_.live)
      p.items.push_back(themed(action("Play", "Close the launcher and play. Slippi Online (Unranked, Direct, Teams) is in the game's main menu; "
                                              "the menu buttons bring the launcher back.",
                                      [] { return Outcome::Play; }), "play"));
    else
      p.items.push_back(themed(action("Play", "Start the game. Slippi Online (Unranked, Direct, Teams) is in the game's main menu.",
                                      [] { return Outcome::Play; }), "play"));
    if (replays_page_ >= 0)
      p.items.push_back(themed(link("Replay", "Your recorded matches: who played, how it went, the statistics, and clips.", replays_menu_page_), "replays"));
    p.items.push_back(themed(link("Online", "Slippi Online: input delay, quick chat, input suggestions and spectators.", online), "online"));
    p.items.push_back(themed(link("Game", has_ai ? "The engine (Recomp or Native), codes (Slippi's and the port's, rumble, background input), the menu "
                                                   "buttons, and Phillip's AI on a port."
                                                 : "The engine (Recomp or Native), codes (Slippi's and the port's, rumble, background input) and the "
                                                   "menu buttons.", game), "game"));
    if (has_controls) p.items.push_back(themed(link("Controls", "Which controller plays as which port, and its buttons.", controls), "controls"));
    p.items.push_back(themed(link("Video", "Renderer, window or fullscreen, V-Sync, resolution and picture.", video), "video"));
    p.items.push_back(themed(link("Audio", "Volume, music and how sound reaches your speakers.", audio), "audio"));
    if (crt >= 0) p.items.push_back(themed(link("CRT", "The game on a 15 kHz CRT: the TV's own mode, and frame delay for the lowest latency.", crt), "crt"));
    p.items.push_back(themed(link("Disc", "The Melee NTSC 1.02 disc image the game plays from.", disc), "disc"));
    p.items.push_back(themed(action("Quit", env_.in_game ? "Close the game. A match in progress is lost." : "Close the game.",
                                    [] { return Outcome::Quit; }), "quit"));
  }
  // ---- video
  {
    Page& p = *pages_[video];
    std::vector<std::string> apis = {"Vulkan"};
    std::vector<gx::RenderApi> api_of = {gx::RenderApi::Vulkan};
    if (env_.d3d12_available) { apis.push_back("Direct3D 12"); api_of.push_back(gx::RenderApi::D3D12); }
    if (env_.d3d11_available) { apis.push_back("Direct3D 11"); api_of.push_back(gx::RenderApi::D3D11); }
    p.items.push_back(choice("Renderer", "Vulkan is the main renderer. Direct3D 12 and Direct3D 11 are for PCs where Vulkan does not start or runs poorly.",
                             apis, [&v, api_of] { for (size_t i = 0; i < api_of.size(); ++i) if (api_of[i] == v.api) return (int)i; return 0; },
                             [&v, api_of](int i) { v.api = i >= 0 && i < (int)api_of.size() ? api_of[i] : gx::RenderApi::Vulkan; }));
    p.items.push_back(choice("Display", "A window, borderless fullscreen, or exclusive fullscreen (the display mode is kept).",
                             {"Window", "Borderless", "Exclusive"},
                             [&v] { return v.exclusive_fullscreen ? 2 : v.fullscreen ? 1 : 0; },
                             [&v](int i) { v.fullscreen = i >= 1; v.exclusive_fullscreen = i == 2; }));
    // Window size: video_choices.h. Aspect ratio and Widescreen refresh the list and move the window to its size nearest in height.
    auto window_sizes = [&v] { return app::window_sizes(v); };
    auto size_index = [&v] { return app::window_size_index(v); };
    auto size_names = [window_sizes] {
      std::vector<std::string> names;
      for (auto& wh : window_sizes()) names.push_back(std::to_string(wh.first) + " x " + std::to_string(wh.second));
      return names;
    };
    const size_t size_row = p.items.size();
    p.items.push_back(choice("Window size", "The size of the game window when it is not fullscreen. The sizes follow the aspect ratio.",
                             size_names(), size_index,
                             [&v](int i) { app::set_window_size(v, i); }));
    p.items.back().refresh = [this, video, size_row, size_names] { pages_[video]->items[size_row].choices = size_names(); };
    auto refit_window = [this, video, size_row, &v] {
      pages_[video]->items[size_row].refresh();
      app::refit_window(v);
    };
    // V-Sync and Display pacing as one row (settings.ini keeps vsync= and display_pacing=): Off, V-Sync,
    // VRR (G-Sync / FreeSync: every frame at once), Frame delay (CRT mode's beam-timed flips on a fixed-
    // refresh panel). The beam simulator shows every refresh: under Off or VRR it uses V-Sync.
    const int sync_row = (int)p.items.size();
    p.items.push_back(choice("Sync", "V-Sync: no tearing. Off: may tear. VRR: G-Sync or FreeSync. Frame delay: fixed-refresh "
                                     "screens; each frame starts late and flips between refreshes, as CRT mode. Lowest latency.",
                             {"Off", "V-Sync", "VRR", "Frame delay"},
                             [&s, &v] { return s.display_pacing == 1 ? 2 : s.display_pacing == 2 ? 3 : v.vsync ? 1 : 0; },
                             [&s, &v](int i) {
                               s.display_pacing = i == 2 ? 1 : i == 3 ? 2 : 0;
                               if (i <= 1) v.vsync = i == 1;
                             }));
    p.items.push_back(choice("NVIDIA Reflex", "NVIDIA GPUs. Each frame starts as late as the GPU allows, so input is read "
                                              "closer to when the frame is shown. Boost also keeps the GPU's clocks up "
                                              "(more power). Not used with CRT mode, frame delay or the beam simulator.",
                             {"Off", "On", "On + Boost"}, [&s] { return std::clamp(s.reflex, 0, 2); },
                             [&s](int i) { s.reflex = i; }));
    p.items.push_back(link("Motion clarity", "Less motion blur on fast flat panels: the CRT beam simulator and its settings.", motion));
    p.items.push_back(choice("Resolution", "Internal resolution. Auto picks the largest whole multiple of 640x480 that fits the window.",
                             {"Auto", "1x", "2x", "3x", "4x", "5x", "6x"}, [&v] { return std::clamp(v.efb_scale, 0, 6); },
                             [&v](int i) { v.efb_scale = i; }));
    p.items.push_back(choice("Aspect ratio", "How the picture fits the window. Auto is 73:60, the shape Melee's camera draws.",
                             {"Auto", "73:60", "4:3", "16:9", "Stretch"}, [&v] { return std::clamp((int)v.aspect, 0, 4); },
                             [&v, refit_window](int i) { v.aspect = (gx::AspectMode)i; refit_window(); }));
    p.items.push_back(choice("Widescreen", "Slippi's widescreen code: the game draws a 16:9 picture.",
                             {"Off", "On"}, [&v] { return v.widescreen ? 1 : 0; },
                             [&v, refit_window](int i) { v.widescreen = i == 1; refit_window(); }));
    p.items.push_back(choice("Antialiasing", "Multisampling smooths the edges of models.",
                             {"Off", "2x", "4x", "8x"}, [&v] { return v.msaa >= 8 ? 3 : v.msaa >= 4 ? 2 : v.msaa >= 2 ? 1 : 0; },
                             [&v](int i) { v.msaa = i == 0 ? 1 : 1 << i; }));
    p.items.push_back(choice("Texture filtering", "Anisotropic filtering keeps textures sharp at an angle.",
                             {"1x", "2x", "4x", "8x", "16x"},
                             [&v] { int i = 0; while (i < 4 && (1 << (i + 1)) <= v.anisotropy) ++i; return i; },
                             [&v](int i) { v.anisotropy = 1 << i; }));
    p.items.push_back(choice("Shaders", "How something new is drawn while its shaders compile. Original: left out (Vulkan) or drawn plainly "
                                        "(Direct3D) for a frame or two. Ubershaders: everything uses one shader that does it all; nothing "
                                        "compiles while playing, but the GPU works harder. Hybrid: drawn correctly by the ubershaders until "
                                        "its own shaders are ready.",
                             {"Original", "Ubershaders", "Hybrid"}, [&v] { return std::clamp(v.shader_mode, 0, 2); },
                             [&v](int i) { v.shader_mode = i; }));
    // CRT mode decides these itself (main.cpp): they are greyed out, showing what it uses, while it is on.
    // On a MiSTer only the picture's own settings are taken: the window stays the player's.
    auto crt_sets = [this](const char* what, bool mister_too) {
      return [this, what, mister_too] {
        const app::CrtSettings& c = settings_.crt;
        const bool on = env_.crt_available && c.enabled && (mister_too || c.output != "mister");
        return on ? std::string(what) : std::string();
      };
    };
    for (Item& it : p.items) {
      if (it.label == "Display") it.locked = crt_sets("On the CRT", false);
      else if (it.label == "Window size") it.locked = crt_sets("CRT mode", false);
      else if (it.label == "Sync") it.locked = crt_sets("Frame delay", true);   // CRT mode times every flip
      else if (it.label == "Resolution") it.locked = crt_sets("1x", true);
      else if (it.label == "Aspect ratio") it.locked = crt_sets("Stretch", false);
      else if (it.label == "Antialiasing") it.locked = crt_sets("Off", true);
    }
    // Sync on VRR: one more row under it.
    {
      Item vrr = choice("VRR + Frame delay", "With VRR on: each frame flipped as late as its work allows, evenly "
                                             "spaced, the game at 59.94 Hz; the beam simulator's refreshes too. Needs "
                                             "G-Sync or FreeSync on, and fullscreen.",
                        {"Off", "On"}, [&s] { return s.vrr_frame_delay ? 1 : 0; }, [&s](int i) { s.vrr_frame_delay = i == 1; });
      vrr.locked = crt_sets("Frame delay", true);
      vrr.on_resume = env_.in_game;   // made after mark_restart_items: pacing is set up again on resume
      // When each flip is sent: Frame delay and VRR + Frame delay without the beam simulator (with it the
      // screen flips by itself). -1.00 to +0.50 ms in 0.05 ms steps, on top of what frame delay learns. Live.
      std::vector<std::string> flips;
      for (int us = -1000; us <= 500; us += 50) {
        char b[16];
        std::snprintf(b, sizeof b, "%+.2f ms", us / 1000.0);
        flips.push_back(us == 0 ? "Auto" : b);
      }
      Item flip = choice("Flip timing", "When Frame delay sends each flip. A tear line at the top: go lower (earlier). "
                                        "At the bottom: higher. Auto: as frame delay learns.",
                         flips, [&v] { return std::clamp((v.beam_flip_us + 1000) / 50, 0, 30); },
                         [&v](int i) { v.beam_flip_us = i * 50 - 1000; });
      flip.locked = crt_sets("CRT mode", true);
      place_rows_ = [this, video, sync_row, vrr, flip] {
        Page& pg = *pages_[video];
        auto& items = pg.items;
        if (sync_row >= (int)items.size()) return;
        int at = sync_row + 1;
        auto place = [&](const Item& row, bool want) {
          const bool there = at < (int)items.size() && items[(size_t)at].label == row.label;
          if (want && !there) {
            items.insert(items.begin() + at, row);
            if (pg.cursor >= at) ++pg.cursor;
          } else if (!want && there) {
            items.erase(items.begin() + at);
            if (pg.cursor >= at) --pg.cursor;
          }
          if (want) ++at;
        };
        const int pacing = settings_.display_pacing;
        place(vrr, pacing == 1);
        place(flip, !settings_.video.beam_sim && (pacing == 2 || (pacing == 1 && settings_.vrr_frame_delay)));
      };
      place_rows_();
    }
    // ---- Video > Motion clarity: ways to cut sample-and-hold blur. The CRT beam simulator, with the
    // settings RetroArch's crt-beam-simulator.slang offers (its names in brackets); black frame
    // insertion is to come here too. Every renderer has the simulator; a real CRT scans by itself
    // (main.cpp turns it off in CRT mode), so the rows show that there.
    Page& m = *pages_[motion];
    m.items.push_back(choice("CRT beam simulator",
                             "Blur Busters' rolling CRT scan: much less motion blur. For screens at a whole "
                             "multiple of 60 Hz, 120 to 960. Turn off the screen's own strobing or BFI, and use SDR.",
                             {"Off", "On"}, [&v] { return v.beam_sim ? 1 : 0; }, [&v](int i) { v.beam_sim = i == 1; }));
    m.items.push_back(range("Brightness", "Brightness against clarity: how much of the picture's light each pixel may spend "
                                          "(GAIN_VS_BLUR). Lower is clearer in motion and darker. About 70% suits 240 Hz and up, about 50% 120 Hz.",
                            &v.beam_gain_pct, 10, 100, 5, "%"));
    {
      std::vector<std::string> gammas;
      for (int g = 18; g <= 28; ++g) gammas.push_back(std::to_string(g / 10) + "." + std::to_string(g % 10));
      m.items.push_back(choice("Gamma", "The screen's own gamma (GAMMA): 2.2 or 2.4, as the screen is set. A wrong value shows "
                                        "as faint horizontal bands that move.",
                               gammas, [&v] { return std::clamp((int)std::lround(v.beam_gamma * 10.0f) - 18, 0, 10); },
                               [&v](int i) { v.beam_gamma = (18 + i) / 10.0f; }));
    }
    m.items.push_back(choice("Scan direction", "Which way the beam travels (SCAN_DIRECTION). Down suits most screens; the others a "
                                               "turned one. Off: no rolling scan, the whole picture flashes each frame.",
                             {"Off", "Down", "Up", "Right", "Left"},
                             [&v] { return std::clamp(v.beam_scan, 0, 4); }, [&v](int i) { v.beam_scan = i; }));
    m.items.push_back(range("Scan start", "Where in the picture the beam starts, wrapping round (RetroArch's raster position, "
                                          "POS_MOD). 0% starts at the top, as a CRT does.",
                            &v.beam_pos_pct, 0, 95, 5, "%"));
    m.items.push_back(choice("LCD protection", "Keeps an LCD from holding a faint image when a frame is an even number of "
                                               "refreshes (120, 240, 360 Hz). Others, as 300 Hz, need none. An OLED can turn it off.",
                             {"Off", "On"}, [&v] { return v.beam_lcd ? 1 : 0; }, [&v](int i) { v.beam_lcd = i == 1; }));
    m.items.push_back(choice("Beam timing", "Steady: every frame's scan is the same length, the cleanest picture. Stretch: less delay "
                                            "online, but now and then a scan is a refresh longer or shorter, which can flicker.",
                             {"Steady", "Stretch"}, [&v] { return v.beam_timing == 1 ? 1 : 0; }, [&v](int i) { v.beam_timing = i; }));
    for (Item& it : m.items) it.locked = crt_sets("Off on the CRT", true);
  }
  // ---- audio
  {
    Page& p = *pages_[audio];
    p.items.push_back(range("Volume", "The game's volume.", &s.volume, 0, 100, 5, "%"));
    p.items.push_back(range("Music", "Music volume, from the disc's own tracks.", &s.music, 0, 100, 5, "%"));
    {
      // Windows' default, then each output device by name.
      std::vector<std::string> names = {"Windows default"};
      std::vector<std::string> ids = {""};
      for (const auto& d : env_.audio_devices) { ids.push_back(d.first); names.push_back(d.second); }
      p.items.push_back(choice("Device", "Where the sound goes. Windows default follows the device chosen in Windows.", names,
                               [&v, ids] {
                                 for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == v.audio_device) return (int)i;
                                 return 0;
                               },
                               [&v, ids](int i) { v.audio_device = ids[(size_t)i]; }));
    }
    p.items.push_back(choice("Output", "Auto adapts the buffer to this PC. Low latency keeps the size below. Exclusive takes the device for the game alone.",
                             {"Auto", "Low latency", "Exclusive"}, [&v] { return std::clamp(v.audio_mode, 0, 2); },
                             [&v](int i) { v.audio_mode = i; }));
    p.items.push_back(range("Buffer", "Sound buffer with Low latency. Smaller is sooner; too small crackles.",
                            &v.audio_buffer_ms, 10, 100, 5, " ms"));
  }
  // ---- online
  {
    Page& p = *pages_[online];
    p.items.push_back(range("Delay", "Slippi Online input delay in frames. 2 is Slippi's default; raise it on a poor connection.",
                            &s.delay, 1, 9, 1, " frames"));
    p.items.push_back(choice("Other players' skins",
                             "In a lobby's rooms. Everyone's: you see the skins the others made for their characters. "
                             "Only mine: you see your own, and theirs in the game's own colors. Also in the lobby's Settings.",
                             {"Only mine", "Everyone's"}, [&s] { return s.other_skins ? 1 : 0; }, [&s](int i) { s.other_skins = i; }));
    p.items.push_back(toggle("Auto delay",
                             "Each match picks its delay from the ping: 2 frames up to about 130 ms, 3 around 200 ms, "
                             "4 above that. Needs an opponent on this build or Melee Unlocked; otherwise Delay is used.",
                             &s.auto_delay));
    p.items.push_back(choice("Offline delay", "Your controller reaches the game this many frames late in offline matches too, "
                                              "so offline feels like online. Set it to your usual online delay.",
                             {"Off", "1 frame", "2 frames", "3 frames", "4 frames", "5 frames", "6 frames", "7 frames", "8 frames", "9 frames"},
                             [&s] { return std::clamp(s.offline_delay, 0, 9); }, [&s](int i) { s.offline_delay = i; }));
    p.items.push_back(choice("Quick chat", "Slippi's quick chat messages.",
                             {"On", "Direct only", "Off"}, [&s] { return std::clamp(s.chat, 0, 2); }, [&s](int i) { s.chat = i; }));
    p.items.push_back(toggle("Input suggestions",
                             "Sends your controller's changes between frames so the other player predicts you sooner "
                             "(like 16 ms less ping).",
                             &s.input_suggestions));
    p.items.push_back(toggle("Early inputs",
                             "Sends each controller change the moment it happens to players on this build or Melee Unlocked, "
                             "so their game guesses you right more often (fewer, shorter rollbacks). On Native, theirs are used too.",
                             &s.early_inputs));
    p.items.push_back(toggle("Variable online delay",
                             "Native engine, 1v1: when the connection has room, plays one frame less delay and waits inside "
                             "each frame instead, so your presses show sooner. Turns itself off for an opponent it doesn't suit.",
                             &s.variable_delay));
    p.items.push_back(toggle("Ping display", "Shows each other player's ping in the top left during online matches.",
                             &s.ping_display));
    p.items.push_back(toggle("Spectators", "Lets Slippi Launcher watch and broadcast your games.", &s.spectator));
    if (yougame >= 0) {   // YouGame (runtime/online): its own page with the account, Sign in and Sign out
      Item yg = link("YouGame", "", yougame);
      yg.describe = [this] { return "Sign in to YouGame or sign out. " + env_.yougame.account_describe(); };
      p.items.push_back(std::move(yg));
    }
  }
  // ---- online > YouGame
  if (yougame >= 0) {
    Page& p = *pages_[yougame];
    Item account = action("Account", "", {});   // shows who is signed in; A does nothing
    account.value = env_.yougame.account_value;
    account.describe = env_.yougame.account_describe;
    p.items.push_back(std::move(account));
    // One row: Sign in while signed out (a code, copied and opened in the browser), Sign out while signed in
    // (asked first, over the dimmed menu).
    Item sign = action("Sign in", "", [this] {
      if (!env_.yougame.signed_in()) { env_.yougame.sign_in(); return Outcome::None; }
      confirm_title_ = "Sign out of YouGame?";
      confirm_text_ = "Signing in again needs a new code.";
      confirm_yes_ = false;   // No is chosen first
      confirm_action_ = env_.yougame.sign_out;
      confirm_open_ = true;
      return Outcome::None;
    });
    sign.label_fn = [this] { return env_.yougame.signed_in() ? std::string("Sign out") : std::string("Sign in"); };
    sign.value = [this] { return env_.yougame.signed_in() ? std::string() : env_.yougame.sign_in_value(); };
    sign.describe = [this] {
      return env_.yougame.signed_in() ? std::string("Signs this game out of YouGame. You're asked first.") : env_.yougame.sign_in_describe();
    };
    p.items.push_back(std::move(sign));
  }
  // ---- game
  if (has_replays) {
    Page& rm = *pages_[replays_menu_page_];
    rm.items.push_back(link("Browse", "Your recorded matches: filter them, star the ones to keep, and open one for its statistics, "
                                      "clips and the replay player.", replays_page_));
    rm.items.push_back(link("Settings", "The folder your replays are in, Slippi's replays, the clip buttons, and what you hear while a replay plays.", replay_settings_page_));
    Page& rs = *pages_[replay_settings_page_];
    if (folder_page_ >= 0) {
      Item i;
      i.kind = Item::Link;
      i.label = "Replay folder";
      i.link = folder_page_;
      i.value = [this] {   // its name alone
        const std::string f = short_path(full_path(env_.replays.folder), 1000);
        const size_t slash = f.rfind('/');
        return slash == std::string::npos || slash + 1 == f.size() ? f : f.substr(slash + 1);
      };
      i.describe = [this] { return "Your matches are recorded in " + short_path(full_path(env_.replays.folder)) + ", and Browse shows the replays there. A chooses another folder."; };
      rs.items.push_back(i);
    }
    if (env_.replays.slippi_folders) {
      Item i = toggle("Slippi's replays", "", &settings_.slippi_replays);
      i.describe = [this] {
        std::string where;
        for (const std::string& f : slippi_found_) where += (where.empty() ? "" : " and ") + short_path(f);
        return where.empty() ? std::string("Browse shows the replays Slippi recorded too. No Slippi replay folder was found on this PC.")
                             : "Browse shows the replays Slippi recorded too, from " + where + ". They are only read, never changed.";
      };
      rs.items.push_back(i);
    }
    {
      Item i;
      i.kind = Item::Choice;
      i.label = "Clip buttons";
      i.description = "Pressed during a match, they mark a clip in its replay at that moment (on release, so the menu buttons never "
                      "mark one). The marks show on the replay's timeline. A records new ones; left or right turns them off.";
      i.choices = {"On", "Off"};
      uint16_t* v = &settings_.clip_buttons;
      i.combo = v;
      i.get = [v] { return *v ? 0 : 1; };
      i.set = [this, v](int k) {
        if (k == 1) { if (*v) combo_last_[v] = *v; *v = 0; return; }
        if (!*v) { auto it = combo_last_.find(v); *v = it != combo_last_.end() && it->second ? it->second : app::kDefaultClipButtons; }
      };
      rs.items.push_back(i);
    }
    {
      Item i;
      i.kind = Item::Choice;
      i.label = "Replay sound";
      i.description = "What you will hear while a replay plays on its page: the stage's music and the match's sounds, the sounds only, or nothing.";
      i.choices = {"Everything", "Sound only", "Muted"};
      i.get = [this] { return settings_.replay_audio; };
      i.set = [this](int k) { settings_.replay_audio = k; };
      rs.items.push_back(i);
    }
  }
  {
    Page& p = *pages_[game];
    p.items.push_back(choice("Engine", "Which game runs. Recomp: Melee's own code translated for the PC. Native: the Source Port, "
                                       "the Melee decomp built for the PC (melee_game.dll beside the program). Both play the same "
                                       "game; Native is newer. It takes effect when the game starts.",
                             {"Recomp", "Native"}, [&s] { return s.engine == "native" ? 1 : 0; },
                             [&s](int i) { s.engine = i == 1 ? "native" : "recomp"; }));
    p.items.push_back(link("Codes", "Rumble, background input, the codes you can switch, and every code the game is built with.", codes));
    {
      using namespace app;
      p.items.push_back(combo_row("Menu buttons", "Held together on any controller, they open this menu in the game (not in an online "
                                                  "match). A records new ones; left or right turns them off.",
                                  &s.menu_buttons, true));
      if (replays_page_ < 0)
        p.items.push_back(combo_row("Clip buttons", "Pressed during a match, they mark a clip in its replay at that moment (on release, "
                                                    "so the menu buttons never mark one). A records new ones; left or right turns them off.",
                                    &s.clip_buttons, false));
    }
    if (has_ai) {
      p.items.push_back(link("AI", "Phillip's AI plays a port by itself (offline). A opens its page: the port, the AI, who it plays "
                                   "like, and downloads.", ai_page_));
    }
  }
  // ---- codes: the switches, then every code set the game is compiled with (A lists its codes)
  {
    Page& p = *pages_[codes];
    p.headers = {"", "", ""};
    p.items.push_back(toggle("Rumble", "Controller rumble.", &s.rumble));
    p.items.push_back(toggle("Background input", "Controllers keep playing while another window is in front.", &s.background_input));
    p.items.push_back(toggle("PAL stock icons", "Port code: the stock icons at PAL's size and place (UnclePunch).", &s.pal_stock_icons));
    p.items.push_back(toggle("Screen shake", "Port code: turn off to stop the screen shaking on hits, KOs and collisions.", &s.no_screen_shake, true));
    p.items.push_back(toggle("Lagless FoD", "Slippi code: Fountain of Dreams without its particles and reflections (Achilles, Myougi, Dan Salvato).",
                             &s.lagless_fod));
    if (env_.live) {
      p.items.back().scene = [&s] { return std::string(s.lagless_fod ? "fod|lagless" : "fod|reflections"); };
      p.items.back().description += " The preview shows the stage as it is set.";
    }
    // Slippi's optional codes that change only what is drawn: each player's own choice, online too.
    p.items.push_back(toggle("Freeze FD background", "Slippi code: Final Destination's background stays on its first form (Fizzi).",
                             &s.freeze_fd));
    p.items.push_back(toggle("Center 2P HUD", "Slippi code: with only ports 1 and 2 playing, their percents sit in the middle "
                                              "(UnclePunch, Fizzi).", &s.center_2p_hud));
    p.items.push_back(toggle("Red flash on missed L-cancel", "Slippi code: a fighter flashes red after a missed L-cancel; online "
                                                             "only your own (Achilles1515, Fizzi).", &s.flash_red_lcancel));
    p.items.push_back(toggle("Friendly indicators", "Slippi code: online, your tag reads YOU and a teammate gets an indicator "
                                                    "(Fizzi, UnclePunch).", &s.friendly_indicators));
    // What each compiled set does, in the port's words (the file's notes are written for Dolphin).
    static const struct { const char* name; const char* what; } kAbout[] = {
        {"Required: General Codes", "Slippi's base: everything unlocked, tournament rules, UCF 0.84, Salty Runback, neutral spawns, "
                                    "CSS and menu fixes. Always on."},
        {"Required: Slippi Recording", "Sends every match to the Slippi device: replays, spectating, and what Phillip's AI sees. Always on."},
        {"Required: Slippi Online", "Slippi Online: rollback, the online menus, the name entry screen and their fixes. Always on."},
        {"Recommended: Normal Lag Reduction", "A frame less input lag (Hannes Mann). Always on."},
        {"Recommended: Apply Delay to all In-Game Scenes", "Slippi's input delay in every in-game scene. Always on."},
        {"Optional: Widescreen 16:9", "16:9 widescreen. It follows Widescreen on the Video page."},
    };
    for (size_t k = 0; k < code_sets_.size(); ++k) {
      const CodeSet& set = code_sets_[k];
      if (set.name.find("Lagless FoD") != std::string::npos) continue;   // the switch above
      if (set.name.find("Freeze Final Destination") != std::string::npos || set.name.find("Center Align 2P HUD") != std::string::npos ||
          set.name.find("Flash Red on Failed L-Cancel") != std::string::npos ||
          set.name.find("Show Friendly Player Indicators") != std::string::npos) continue;   // the switches above
      Item i;
      i.kind = Item::Action;
      i.label = set.name;
      std::string about;
      for (const auto& a : kAbout) if (set.name == a.name) about = a.what;
      if (about.empty()) about = set.notes.empty() ? "Always on." : set.notes;
      // The authors, or the first two "and others" when the list is long.
      std::string by = set.authors;
      if (by.size() > 40) {
        const size_t first = by.find(','), second = first == std::string::npos ? first : by.find(',', first + 1);
        if (second != std::string::npos) by = by.substr(0, second) + " and others";
      }
      i.description = about + (by.empty() ? "" : " By " + by + ".");
      // Shown, not changed here (A does nothing on them): their state is the build's, or another page's.
      if (set.name == "Optional: Widescreen 16:9") i.value = [&v] { return std::string(v.widescreen ? "On" : "Off"); };
      else i.value = [] { return std::string("On"); };
      if (!set.codes.empty()) {
        i.link = code_list_page_;   // the arrow; A lists its codes
        const int index = (int)k;
        i.act = [this, index] { code_set_ = index; enter(code_list_page_); return Outcome::None; };
        i.description += " A lists its " + std::to_string(set.codes.size()) + (set.codes.size() == 1 ? " code." : " codes.");
      }
      p.items.push_back(i);
    }
    // The port's own switches over Slippi's lines (port/recomp/gecko.py PORT_CODES, TWO_WAY_TEXT).
    {
      Item i;
      i.kind = Item::Action;
      i.label = "Port: Results Screen Offline";
      i.description = "After an offline VS match the results screen shows, as on a console; online, Slippi goes straight back to the "
                      "character screen. A and B held still replay the match (Salty Runback).";
      i.value = [] { return std::string("Offline"); };
      p.items.push_back(i);
    }
  }
  // ---- controls: a row per port (left and right pick the device, A opens its buttons)
  if (has_controls) {
    Page& p = *pages_[controls];
    ControlsAccess& ca = env_.controls;
    for (int port = 0; port < 4; ++port) {
      const std::string label = "Port " + std::to_string(port + 1);
      Item i = choice(label.c_str(), "", ca.sources, [&ca, port] { return ca.source(port); },
                      [&ca, port](int s) { ca.set_source(port, s); });
      i.link = buttons;   // A opens the buttons of this port's device
      i.describe = [&ca, port] {
        const std::string name = ca.sources[(size_t)std::clamp(ca.source(port), 0, (int)ca.sources.size() - 1)];
        if (name == "None") return std::string("Nothing plays as this port. A button pressed on a controller takes the first free one.");
        return name + (ca.connected(port) ? " is connected." : " is not connected now.") +
               " Left and right choose the controller; A sets its buttons.";
      };
      p.items.push_back(i);
    }
  }
  // ---- CRT mode (app/crt_mode.cpp): the mode's settings take effect when the program starts again;
  // the hidden lines, flip wait and frame budget at once (frame delay takes them live).
  if (crt >= 0) {
    Page& p = *pages_[crt];
    app::CrtSettings& c = s.crt;
    Item on = choice("CRT mode", "", {"Off", "On"}, [&c] { return c.enabled ? 1 : 0; }, [&c](int i) { c.enabled = i == 1; });
    on.describe = [this, &c] {
      if (c.enabled && !env_.crt_status.empty()) return env_.crt_status;
      if (c.output == "mister") return std::string("Streams the game to a MiSTer running the Groovy core, which drives the CRT.");
      return std::string("Switches the CRT on the AMD card (CRT Emudriver) into the game's mode. It must be Windows' main display.");
    };
    p.items.push_back(on);
    p.items.push_back(choice("Output", "Where the CRT is: on this PC's AMD card (CRT Emudriver), or on a MiSTer with the Groovy core, over the network.",
                             {"This PC", "MiSTer"}, [&c] { return c.output == "mister" ? 1 : 0; },
                             [&c](int i) { c.output = i == 1 ? "mister" : "emudriver"; }));
    {
      // The MiSTer's address: found on the network with A (no typing), or left to be found at each start.
      Item m = action("MiSTer", "", [this, &c] {
        if (!env_.find_misters) return Outcome::None;
        const std::vector<std::string> found = env_.find_misters();
        if (found.empty()) { mister_note_ = "No Groovy MiSTer answered. Load the Groovy core on it, then press A again."; return Outcome::None; }
        // Each press moves on to the next MiSTer found, when there are several.
        size_t next = 0;
        for (size_t i = 0; i < found.size(); ++i) if (found[i] == c.mister_host) next = (i + 1) % found.size();
        c.mister_host = found[next];
        mister_note_ = found.size() > 1 ? std::to_string(found.size()) + " MiSTers found: A picks the next one." : "Found.";
        if (env_.save) env_.save();
        return Outcome::None;
      });
      m.value = [&c] { return c.mister_host.empty() ? std::string("Automatic") : c.mister_host; };
      m.describe = [this] {
        std::string d = "A looks for a MiSTer running the Groovy core on the network. Automatic finds one at each start.";
        return mister_note_.empty() ? d : mister_note_;
      };
      p.items.push_back(m);
    }
    p.items.push_back(choice("MiSTer compression", "LZ4 sends less over the network (for a slow link). Off is the lowest latency on wired gigabit.",
                             {"Off", "LZ4"}, [&c] { return c.mister_lz4 ? 1 : 0; }, [&c](int i) { c.mister_lz4 = i == 1; }));
    p.items.push_back(choice("Scan", "480i is the game's own picture. 240p shows every other line, as many players prefer.",
                             {"480i", "240p"}, [&c] { return c.interlaced ? 0 : 1; }, [&c](int i) { c.interlaced = i == 0; }));
    {
      static const char* presets[] = {"generic_15", "arcade_15", "ntsc"};
      p.items.push_back(choice("Monitor", "Switchres' preset for the TV: generic_15 suits most consumer sets.",
                               {"Generic 15 kHz", "Arcade 15 kHz", "NTSC"},
                               [&c] { for (int i = 0; i < 3; ++i) if (c.monitor == presets[i]) return i; return 0; },
                               [&c](int i) { c.monitor = presets[i]; }));
    }
    p.items.push_back(choice("Pixel clock", "2560 wide lands the refresh rate closest to 59.94 Hz. 640 for a driver without it. (Not used by a MiSTer.)",
                             {"2560 (super)", "640"}, [&c] { return c.super_width ? 0 : 1; },
                             [&c](int i) { c.super_width = i == 0 ? 2560 : 0; }));
    {
      std::vector<std::string> widths;
      for (int k = 80; k <= 120; k += 2) widths.push_back(std::to_string(k) + "%");
      p.items.push_back(choice("Picture width", "How wide the picture is on the TV.", widths,
                               [&c] { return std::clamp((int)std::lround((c.h_size * 100.0 - 80.0) / 2.0), 0, 20); },
                               [&c](int i) { c.h_size = (80 + 2 * i) / 100.0; }));
    }
    p.items.push_back(range("Horizontal position", "Moves the picture right (+) or left (-).", &c.h_shift, -40, 40, 1, ""));
    p.items.push_back(range("Vertical position", "Moves the picture down (+) or up (-), in lines.", &c.v_shift, -20, 20, 1, ""));
    if (env_.tear.info) {
      Item t = action("Tear-line test", "A moving pattern with the hidden lines in red: tune them and the flip timing live, from the pad.",
                      [this] {
                        TearInfo info;
                        if (!env_.tear.info(info)) return Outcome::None;
                        tear_test_ = true; tear_row_ = 0; tear_frame_ = 0;
                        if (env_.tear.reset) env_.tear.reset();
                        return Outcome::None;
                      });
      t.describe = [this] {
        TearInfo info;
        if (env_.tear.info && env_.tear.info(info)) return std::string("A moving pattern with the hidden lines in red: tune them and the flip timing live, from the pad.");
        return std::string("Turn CRT mode on (the program starts again) to run the test on the CRT.");
      };
      p.items.push_back(t);
    }
    const size_t live_from = p.items.size();
    p.items.push_back(range("Top hidden lines", "Picture lines at the top the TV does not show: a late frame torn there is never seen.",
                            &c.top_overscan, 0, 20, 1, ""));
    p.items.push_back(range("Bottom hidden lines", "The same at the bottom. 0 makes every early frame wait for the blanking.",
                            &c.bottom_overscan, 0, 20, 1, ""));
    p.items.push_back(range("Flip wait", "Lines into the blanking before a frame flips. Raise it if a tear shows at the very bottom.",
                            &c.flip_delay, 0, 12, 1, " lines"));
    {
      static const double q[] = {0.95, 0.98, 0.99, 0.995};
      p.items.push_back(choice("Frame budget", "Share of recent frames the start time leaves room for. Higher: fewer tears, more latency.",
                               {"95%", "98%", "99%", "99.5%"},
                               [&c] { int best = 0; for (int i = 0; i < 4; ++i) if (std::fabs(q[i] - c.quantile) < std::fabs(q[best] - c.quantile)) best = i; return best; },
                               [&c](int i) { c.quantile = q[i]; }));
    }
    {
      static const int room[] = {1, 3, 5, 8};
      p.items.push_back(choice("Rollback room",
                               "Online: room for rollbacks. Less is lower latency; a deeper one tears.",
                               {"None", "2 frames", "4 frames", "Full (7)"},
                               [&c] { int best = 0; for (int i = 0; i < 4; ++i) if (std::abs(room[i] - c.online_reserve) < std::abs(room[best] - c.online_reserve)) best = i; return best; },
                               [&c](int i) { c.online_reserve = room[i]; }));
    }
    // These reach frame delay at once while CRT mode runs.
    for (size_t i = live_from; i < p.items.size(); ++i) {
      Item& it = p.items[i];
      it.set = [this, set = std::move(it.set)](int v) { set(v); if (env_.tear.apply) env_.tear.apply(); };
      it.description += " Applies at once.";
    }
  }
  // ---- disc
  {
    Page& p = *pages_[disc];
    Item d = action("Disc image", "", [this] {
      const std::string path = env_.pick_disc ? env_.pick_disc() : std::string();
      if (path.empty() || path == settings_.iso) return Outcome::None;
      settings_.iso = path;
      if (env_.save) env_.save();
      return Outcome::Restart;
    });
    d.value = [this] {
      const std::string& iso = settings_.iso;
      const size_t slash = iso.find_last_of("/\\");
      return slash == std::string::npos ? iso : iso.substr(slash + 1);
    };
    d.description = env_.vanilla_disc ? "Melee NTSC 1.02, checked. Press A to choose another disc image."
                                      : "This is not the retail NTSC 1.02 disc: online play will not match Slippi. Press A to choose another.";
    p.items.push_back(d);
  }
}

void Menu::build_buttons_page(Page& p) {
  ControlsAccess& ca = env_.controls;
  const int port = controls_port_;
  p.title = "Port " + std::to_string(port + 1) + " buttons";
  p.items.clear();
  Item reset;
  reset.kind = Item::Action;
  reset.label = "Defaults";
  reset.description = "Puts every button of this controller back as it was.";
  reset.act = [this, &ca, port] { ca.reset(port); rebuild_buttons_ = true; return Outcome::None; };
  p.items.push_back(reset);
  for (int action : ca.actions(port)) {
    Item i;
    i.kind = Item::Action;
    i.label = ca.action_label(action);
    i.bind_action = action;
    i.value = [&ca, port, action] { return ca.binding(port, action); };
    i.description = "Press A, then the button to use for " + i.label + ". Esc cancels.";
    i.act = [this, action] { capture_ = 1; capture_action_ = action; capture_time_ = time_; return Outcome::None; };
    p.items.push_back(i);
  }
  p.cursor = std::clamp(p.cursor, 0, (int)p.items.size() - 1);
  p.scroll = std::clamp(p.scroll, 0, std::max(0, (int)p.items.size() - kMaxRows));
}

// ---- the AI pages (Game > AI): Phillip's AI on a port, and the published models to download
namespace {
// A model's file name as the menu writes it (the font's underscore is wide): "fox d18 vs marth v3".
std::string shown_name(std::string n) { for (char& c : n) if (c == '_') c = ' '; return n; }
std::string kind_text(const std::string& k) {
  if (k == "rl") return "trained by self-play";
  if (k == "imitation") return "imitating human games";
  return k.empty() ? std::string("of an unknown kind") : k;
}
}  // namespace

// Every port's AI in one string: the AI page is rebuilt when one changes.
static std::string ai_models_key(const app::Settings& s) {
  return s.ai_models[0] + '|' + s.ai_models[1] + '|' + s.ai_models[2] + '|' + s.ai_models[3];
}

void Menu::build_ai_page(Page& p) {
  AiAccess& ai = env_.ai;
  app::Settings& s = settings_;
  p.built = ai.generation ? ai.generation() : 0;
  p.built_model = ai_models_key(s);
  p.items.clear();
  const std::vector<AiModel> models = ai.models();
  std::vector<const AiModel*> have;
  for (const AiModel& m : models) if (m.present) have.push_back(&m);
  auto choice = [](const std::string& label, std::vector<std::string> names, std::function<int()> get, std::function<void(int)> set) {
    Item i; i.kind = Item::Choice; i.label = label; i.choices = std::move(names); i.get = std::move(get); i.set = std::move(set); return i;
  };
  // The ports: each has its own AI (none, a preset, or one of the downloaded ones), so several
  // can be Phillip's at once and play each other. Left and right go through them; A lists them.
  // Rows that share a label get a number.
  std::vector<std::string> ai_names = {"Off"}, ai_files = {""};
  for (const AiPreset& a : ai.presets) { ai_names.push_back(a.name); ai_files.push_back(a.id); }
  {
    std::map<std::string, int> seen;
    for (const AiModel* m : have) {
      const int k = ++seen[m->label];
      ai_names.push_back(k > 1 ? m->label + " (" + std::to_string(k) + ")" : m->label);
      ai_files.push_back(m->name);
    }
  }
  std::map<std::string, AiModel> by_file;
  for (const AiModel* m : have) by_file[m->name] = *m;
  for (int port = 1; port <= 4; ++port) {
    const int slot = port - 1;
    std::vector<std::string> names = ai_names, files = ai_files;
    if (std::find(files.begin(), files.end(), s.ai_models[slot]) == files.end()) {
      names.push_back(s.ai_models[slot] + " (not here)");
      files.push_back(s.ai_models[slot]);
    }
    Item i = choice("AI on port " + std::to_string(port), names,
                    [&s, files, slot] { return (int)(std::find(files.begin(), files.end(), s.ai_models[slot]) - files.begin()) % (int)files.size(); },
                    [&s, files, slot](int v) { s.ai_models[slot] = files[(size_t)std::clamp(v, 0, (int)files.size() - 1)]; });
    i.link = mine_page_;   // A opens the list of downloaded AIs for this port
    const size_t downloaded = have.size();
    i.describe = [&ai, &s, downloaded, slot, port, by_file] {
      const std::string& model = s.ai_models[slot];
      if (model.empty())
        return std::string("Phillip's AI plays a port by itself in VS and Training, offline only. Left and right go through the "
                           "presets and your downloaded AIs, A lists them. Give two ports an AI and they play each other.");
      std::string d;
      const auto pre = std::find_if(ai.presets.begin(), ai.presets.end(), [&](const AiPreset& a) { return a.id == model; });
      if (pre != ai.presets.end())
        d = pre->text + " Its AI downloads by itself; until it is here " +
            (pre->id == "*" || !pre->fighter.empty() || pre->id == "@basic" ? "the best one downloaded plays." : "Melee's CPU plays.");
      else if (auto it = by_file.find(model); it == by_file.end())
        d = model + " is not downloaded: Auto plays port " + std::to_string(port) + ".";
      else {
        const AiModel& m = it->second;
        d = shown_name(m.name) + " plays port " + std::to_string(port) + ": " + m.plays + " against " + m.against + ", " + kind_text(m.kind) +
            ", " + std::to_string(m.delay) + " frames of delay, version " + m.version + ". The port opens on the VS character screen as a "
            "CPU with its character; another character gets Auto.";
      }
      bool others = false;
      for (int k = 0; k < 4; ++k) others = others || (k != slot && !s.ai_models[k].empty());
      d += others ? " Each of Phillip's ports plays against the first other fighter in the match: with two of them and nobody else, each other."
                  : " It plays against the first other player.";
      if (!downloaded && pre == ai.presets.end()) d += " Download an AI first (Downloads).";
      else if (ai.runtime_problem) { const std::string why = ai.runtime_problem(); if (!why.empty()) d += " " + why + "."; }
      return d;
    };
    p.items.push_back(i);
  }
  // Who it plays like: the chosen model's players, or every downloaded model's.
  {
    std::vector<std::string> who = {"Its default"};
    auto add = [&who](const std::string& n) {
      auto lower = [](std::string x) { for (char& c : x) c = (char)std::tolower((unsigned char)c); return x; };
      for (const std::string& w : who) if (lower(w) == lower(n)) return;
      who.push_back(n);
    };
    std::vector<std::string> pool;
    if (ai.names) {
      // The ports' chosen models; with a preset among them (or no port chosen yet), every downloaded one.
      bool every = true;
      for (const std::string& model : s.ai_models) if (!model.empty()) every = false;
      for (const std::string& model : s.ai_models) if (!model.empty() && !by_file.count(model)) every = true;
      if (every) { for (const AiModel* m : have) for (const std::string& n : ai.names(m->name)) pool.push_back(n); }
      else for (const std::string& model : s.ai_models) if (!model.empty()) for (const std::string& n : ai.names(model)) pool.push_back(n);
    }
    std::sort(pool.begin(), pool.end(), [](const std::string& a, const std::string& b) {
      std::string x = a, y = b;
      for (char& c : x) c = (char)std::tolower((unsigned char)c);
      for (char& c : y) c = (char)std::tolower((unsigned char)c);
      return x < y;
    });
    for (const std::string& n : pool) add(n);
    for (const std::string& n : s.ai_names) if (!n.empty()) add(n);
    // The character select's window sets it for one port (docs/phillip-on-the-select-2026-12-21.md); here it is for all.
    const bool apart = s.ai_names[0] != s.ai_names[1] || s.ai_names[0] != s.ai_names[2] || s.ai_names[0] != s.ai_names[3];
    if (apart) who.push_back("Each port's own");
    Item i = choice("Plays like", who,
                    [&s, who, apart] {
                      if (apart && (s.ai_names[0] != s.ai_names[1] || s.ai_names[0] != s.ai_names[2] || s.ai_names[0] != s.ai_names[3])) return (int)who.size() - 1;
                      for (size_t k = 1; k < who.size(); ++k) if (who[k] == s.ai_names[0]) return (int)k;
                      return 0;
                    },
                    [&s, who, apart, was = std::vector<std::string>(s.ai_names, s.ai_names + 4)](int v) {
                      const bool own = apart && v == (int)who.size() - 1;
                      for (int k = 0; k < 4; ++k)
                        s.ai_names[k] = own ? was[(size_t)k] : v <= 0 ? std::string() : who[(size_t)std::min(v, (int)who.size() - 1)];
                    });
    i.description = "The player whose games the AIs learned from, for every port. Its default is the player each was trained as; "
                    "a name an AI does not know plays as its default.";
    p.items.push_back(i);
  }
  // The models to download.
  {
    Item i;
    i.kind = Item::Link;
    i.label = "Downloads";
    i.link = downloads_page_;
    const size_t total = models.size(), here = have.size();
    i.value = [total, here] { return total ? std::to_string(here) + " of " + std::to_string(total) : std::string(); };
    i.description = "Every AI Phillip has published (vladfi/phillip-models on Hugging Face): download the ones you want to play against.";
    p.items.push_back(i);
  }
  p.cursor = std::clamp(p.cursor, 0, (int)p.items.size() - 1);
}

void Menu::build_downloads_page(Page& p) {
  AiAccess& ai = env_.ai;
  p.built = ai.generation ? ai.generation() : 0;
  std::vector<AiModel> models = ai.models();
  // No list yet: fetch it once on its own.
  if (models.empty() && !ai_auto_refreshed_ && ai.refresh_state && ai.refresh_state() == 0 && ai.refresh) {
    ai_auto_refreshed_ = true;
    ai.refresh();
  }
  p.items.clear();
  {
    Item i;
    i.kind = Item::Action;
    i.label = "Refresh list";
    i.act = [&ai] { if (ai.refresh) ai.refresh(); return Outcome::None; };
    i.value = [&ai] {
      const int st = ai.refresh_state ? ai.refresh_state() : 0;
      if (st == 1) return std::string("Checking...");
      if (st < 0) return std::string("Failed");
      const std::string d = ai.index_date ? ai.index_date() : std::string();
      return d.empty() ? std::string("Never") : d;
    };
    const size_t count = models.size();
    i.describe = [&ai, count] {
      std::string d = "Gets the list of Phillip's published AIs from Hugging Face.";
      if (ai.refresh_state && ai.refresh_state() < 0 && ai.refresh_error) d += " The last try failed: " + ai.refresh_error() + ".";
      else if (count) d += " " + std::to_string(count) + " AIs; they go into " + ai.folder + ".";
      return d;
    };
    p.items.push_back(i);
  }
  for (const AiModel& m : models) {
    Item i;
    i.kind = Item::Action;
    i.label = m.label;
    i.cols = {std::to_string(m.delay), m.version};
    const std::string name = m.name;
    char mb[32];
    std::snprintf(mb, sizeof mb, "%.0f MB", m.mb);
    const std::string size = mb;
    if (m.present) i.value = [] { return std::string("Ready"); };
    else if (m.download == 2) { const int pct = (int)(m.progress * 100.0); i.value = [pct] { return std::to_string(pct) + "%"; }; }
    else if (m.download == 1) i.value = [] { return std::string("Waiting"); };
    else if (m.download < 0) i.value = [] { return std::string("Failed"); };
    else i.value = [size] { return size; };
    i.act = [this, &ai, m] {
      if (m.present) {
        if (ai_confirm_ == m.name) { ai_confirm_.clear(); if (ai.remove) ai.remove(m.name); }
        else ai_confirm_ = m.name;
      } else if (m.download > 0) {
        if (ai.cancel) ai.cancel(m.name);
      } else if (ai.download) {
        ai.download(m.name);
      }
      return Outcome::None;
    };
    i.describe = [this, m, size] {
      std::string d = shown_name(m.name) + ": plays " + m.plays + " against " + m.against + ", " + kind_text(m.kind) + ", " +
                      std::to_string(m.delay) + " frames of delay, version " + m.version + ", " + size + ".";
      if (m.present) d += ai_confirm_ == m.name ? " Press A again to delete it." : " Downloaded. A deletes it.";
      else if (m.download == 2) d += " Downloading. A stops.";
      else if (m.download == 1) d += " Waiting for the download before it. A takes it off the list.";
      else if (m.download < 0) d += " Failed: " + m.error + ". A tries again.";
      return d;
    };
    p.items.push_back(i);
  }
  p.cursor = std::clamp(p.cursor, 0, (int)p.items.size() - 1);
  if (p.scroll > p.cursor) p.scroll = p.cursor;
}

// ---- the Codes page's sets
std::vector<CodeSet> compiled_code_sets(const std::string& ini) {
  // As port/recomp/gecko.py: [Gecko] codes start at "$name [authors]"; "*" lines are notes; a line's
  // "#name" starts a code inside the set. Compiled: [Gecko_Enabled], and the run-time switches.
  static const char* const kRuntime[] = {"Optional: Widescreen 16:9", "Recommended: Lagless FoD", "Optional: Lagless FoD"};
  std::vector<CodeSet> sets;
  std::vector<std::string> enabled;
  std::string section;
  std::istringstream in(ini);
  std::string line;
  auto trim = [](std::string t) {
    const size_t a = t.find_first_not_of(" \t\r\n"), b = t.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
  };
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty()) continue;
    if (line[0] == '[') { section = line; continue; }
    if (section == "[Gecko_Enabled]") { if (line[0] == '$') enabled.push_back(trim(line.substr(1))); continue; }
    if (section != "[Gecko]") continue;
    if (line[0] == '$') {
      CodeSet set;
      std::string n = line.substr(1);
      const size_t bracket = n.find('[');
      set.name = trim(bracket == std::string::npos ? n : n.substr(0, bracket));
      if (bracket != std::string::npos) {
        const size_t close = n.find(']', bracket);
        set.authors = trim(n.substr(bracket + 1, close == std::string::npos ? std::string::npos : close - bracket - 1));
      }
      sets.push_back(std::move(set));
      continue;
    }
    if (sets.empty()) continue;
    if (line[0] == '*') {
      std::string note = trim(line.substr(1));
      if (note.find_first_not_of("-=_ ") == std::string::npos) continue;   // a ruler line
      sets.back().notes += (sets.back().notes.empty() ? "" : " ") + note;
      continue;
    }
    const size_t hash = line.find('#');
    if (hash != std::string::npos && hash >= 17) {
      const std::string code = trim(line.substr(hash + 1));
      if (!code.empty()) sets.back().codes.push_back(code);
    }
  }
  std::vector<CodeSet> out;
  for (CodeSet& set : sets) {
    bool on = std::find(enabled.begin(), enabled.end(), set.name) != enabled.end();
    for (const char* r : kRuntime) on = on || set.name == r;
    if (on) out.push_back(std::move(set));
  }
  return out;
}

namespace {
// "External/UCF 0.84/UCF/UCF Dashback.asm" -> "UCF Dashback"; "Online/Slippi Online Scene/main.asm" ->
// "Slippi Online Scene: main"; "Debug Menu [Magus, donny2112]" -> "Debug Menu".
std::string code_label(std::string c) {
  // "m-ex codeset generated from https://github.com/..." -> "m-ex codeset"
  if (c.find("://") != std::string::npos) {
    size_t cut = c.find(" generated");
    if (cut == std::string::npos) cut = c.find(" from");
    return cut == std::string::npos ? c : c.substr(0, cut);
  }
  if (const size_t b = c.find(" ["); b != std::string::npos) c = c.substr(0, b);
  if (const size_t b = c.find(" ("); b != std::string::npos) c = c.substr(0, b);
  if (c.size() > 4 && c.compare(c.size() - 4, 4, ".asm") == 0) c.resize(c.size() - 4);
  const size_t last = c.rfind('/');
  if (last == std::string::npos) return c;
  const std::string leaf = c.substr(last + 1);
  const size_t before = last ? c.rfind('/', last - 1) : std::string::npos;
  const std::string parent = c.substr(before == std::string::npos ? 0 : before + 1, last - (before == std::string::npos ? 0 : before + 1));
  if (leaf.rfind(parent, 0) == 0 || parent == "External" || parent == "Common" || parent == "Online") return leaf;
  return parent + ": " + leaf;
}
}  // namespace

// The codes of one compiled set (A on its row of the Codes page).
void Menu::build_code_list_page(Page& p) {
  p.items.clear();
  p.cursor = 0;
  p.scroll = 0;
  if (code_set_ < 0 || code_set_ >= (int)code_sets_.size()) return;
  const CodeSet& set = code_sets_[(size_t)code_set_];
  p.title = set.name.substr(set.name.find(':') == std::string::npos ? 0 : set.name.find(':') + 2);
  p.headers = {"", "", ""};
  for (const std::string& c : set.codes) {
    Item i;
    i.kind = Item::Action;
    i.label = code_label(c);
    i.description = c + ". Part of " + set.name + ".";
    p.items.push_back(i);
  }
}

// Your AIs (A on the AI page's "Phillip AI"): the downloaded ones; A picks one and goes back.
void Menu::build_mine_page(Page& p) {
  AiAccess& ai = env_.ai;
  app::Settings& s = settings_;
  const int slot = std::clamp(ai_pick_port_, 0, 3);   // the port whose row opened the list
  p.built = ai.generation ? ai.generation() : 0;
  p.title = "Port " + std::to_string(slot + 1) + "'s AI";
  p.items.clear();
  {
    Item i;
    i.kind = Item::Action;
    i.label = "Off";
    i.value = [&s, slot] { return s.ai_models[slot].empty() ? std::string("Chosen") : std::string(); };
    i.description = "Phillip does not play port " + std::to_string(slot + 1) + ".";
    i.act = [this, &s, slot] { s.ai_models[slot].clear(); return leave(); };
    p.items.push_back(i);
  }
  int chosen = 0;
  for (const AiPreset& a : ai.presets) {
    Item i;
    i.kind = Item::Action;
    i.label = a.name;
    const std::string id = a.id;
    i.value = [&s, id, slot] { return s.ai_models[slot] == id ? std::string("Chosen") : std::string(); };
    i.description = a.text + " Its AI downloads by itself.";
    i.act = [this, &s, id, slot] { s.ai_models[slot] = id; return leave(); };
    if (s.ai_models[slot] == id) chosen = (int)p.items.size();
    p.items.push_back(i);
  }
  for (const AiModel& m : ai.models()) {
    if (!m.present) continue;
    Item i;
    i.kind = Item::Action;
    i.label = m.label;
    i.cols = {std::to_string(m.delay), m.version};
    const std::string name = m.name;
    i.value = [&s, name, slot] { return s.ai_models[slot] == name ? std::string("Chosen") : std::string(); };
    i.description = shown_name(m.name) + ": plays " + m.plays + " against " + m.against + ", " + kind_text(m.kind) + ", " +
                     std::to_string(m.delay) + " frames of delay, version " + m.version + ".";
    i.act = [this, &s, name, slot] { s.ai_models[slot] = name; return leave(); };
    if (s.ai_models[slot] == name) chosen = (int)p.items.size();
    p.items.push_back(i);
  }
  // The last row: more of them.
  {
    Item i;
    i.kind = Item::Link;
    i.label = "Download more";
    i.link = downloads_page_;
    i.description = "Every AI Phillip has published (vladfi/phillip-models on Hugging Face): download the ones you want to play against.";
    p.items.push_back(i);
  }
  // Opening the page starts on the AI that is chosen now.
  if (p.cursor < 0) p.cursor = chosen;
  p.cursor = std::clamp(p.cursor, 0, (int)p.items.size() - 1);
  if (p.cursor < p.scroll || p.cursor >= p.scroll + visible_rows(p)) p.scroll = std::max(0, p.cursor - visible_rows(p) + 1);
}

void Menu::open_page(const std::string& name) {
  // "roomname": the lobby page's keyboard alone, for the player's room's name (the game's Room Rules).
  if (name == "roomname" && lobby_page_ >= 0 && lobby_) {
    enter(lobby_page_);
    LobbyUi& u = *lobby_;
    u.screen = LobbyUi::RoomName;
    u.keyboard = 3;
    u.typing.clear();
    u.key_row = 0;
    u.key_col = 0;
    if (env_.lobby.view)
      for (const LobbyView::Room& r : env_.lobby.view().rooms)
        if (r.mine) u.typing = r.name;
    return;
  }
  if (name.compare(0, 7, "replay:") == 0 && replay_page_ >= 0) {   // one replay's, by its file (the results screen's)
    replay::Summary r;
    r.path = name.substr(7);
    open_replay(r);
    return;
  }
  const std::string want = name == "replay" ? "replays" : name.compare(0, 10, "cosmetics_") == 0 && name != "cosmetics_select" ? "cosmetics" : name;   // one replay's page needs its replay picked, a skin's its skin
  for (size_t i = 0; i < pages_.size(); ++i)
    if (pages_[i]->name == want) { enter((int)i); return; }
  enter(0);
}

void Menu::set_close_page(const std::string& name) {
  const std::string want = name.compare(0, 7, "replay:") == 0 ? "replay" : name == "replay" ? "replays" : name == "roomname" ? "lobby" : name;
  close_page_ = -1;
  for (size_t i = 0; i < pages_.size(); ++i)
    if (pages_[i]->name == want) close_page_ = (int)i;
}

std::string Menu::page_name() const { return restart_to_play_ ? "play" : pages_[page_]->name; }

void Menu::enter(int page) {
  if (pages_[page]->buttons && page != page_) { pages_[page]->cursor = 0; pages_[page]->scroll = 0; }
  // The drum turns forward into a page under this one, back otherwise.
  if (started_ && page != page_) {
    tr_from_ = page_;
    tr_dir_ = pages_[page]->parent == page_ ? 1 : -1;
    tr_since_ = time_;
  }
  page_ = page;
  if (page_ == lobby_page_ && lobby_) lobby_->screen = LobbyUi::Decide;   // the lobby's own screen: open or not
  if (pages_[page_]->buttons) build_buttons_page(*pages_[page_]);
  if (page_ == ai_page_) build_ai_page(*pages_[page_]);
  if (page_ == downloads_page_) build_downloads_page(*pages_[page_]);
  if (page_ == mine_page_) { pages_[page_]->cursor = -1; build_mine_page(*pages_[page_]); }
  if (page_ == code_list_page_) build_code_list_page(*pages_[page_]);
  if (page_ == replays_page_) build_replays_page(*pages_[page_]);
  if (cosmetics_page(page_)) { cos_note_.clear(); build_cosmetics_page(*pages_[page_], page_); }
  if (audio_page(page_)) { aud_note_.clear(); build_audio_page(*pages_[page_], page_); }
  if (page_ == replay_settings_page_ && env_.replays.slippi_folders) slippi_found_ = env_.replays.slippi_folders();
  if (page_ == folder_page_) {
    folder_at_.clear();   // the drives first, the cursor on the replay folder's: B is always the way back
    folder_shown_.clear();
    folder_note_.clear();
    pages_[page_]->cursor = 0;
    build_folder_page(*pages_[page_]);
  }
  ai_confirm_.clear();
  restart_snapshot_ = restart_key(settings_);
  save_snapshot_ = settings_key(settings_);
  const Page& p = *pages_[page_];
  cursor_y_ = geo_row_top(list_geo(p.wide, browser(p)), p.cursor - p.scroll, (size_t)visible_rows(p));
}

Outcome Menu::leave() {
  const Page& p = *pages_[page_];
  if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
  if (!env_.in_game && restart_key(settings_) != restart_snapshot_) return Outcome::Restart;   // reopens this page after the restart
  if (env_.in_game && page_ == close_page_) return Outcome::Play;   // back to the game's own menu that opened it
  if (p.parent >= 0) enter(p.parent);
  return Outcome::None;
}

int Menu::theme_index() const {
  // The Main Menu row: the one under the cursor there; elsewhere the one whose page this is under.
  const Page& main = *pages_[0];
  int row = -1;
  if (page_ == 0) row = main.cursor;
  else {
    int top = page_;
    while (top >= 0 && pages_[top]->parent > 0) top = pages_[top]->parent;
    for (size_t i = 0; i < main.items.size(); ++i) if (main.items[i].link == top) row = (int)i;
  }
  const bool data = cosmetics_page(page_) || audio_page(page_) || (nuc_page_ >= 0 && page_ == nuc_page_);   // in no list of the launcher's: Melee's own Data page's colour
  if (!data && (row < 0 || row >= (int)main.items.size())) return 0;
  const std::string key = data ? std::string("crt") : main.items[(size_t)row].theme;
  for (int i = 0; i < (int)(sizeof kThemes / sizeof kThemes[0]); ++i) if (key == kThemes[i].key) return i;
  return 0;
}

float Menu::tr_progress() const {
  if (tr_from_ < 0) return 1.0f;
  return std::clamp((float)((time_ - tr_since_) / kTurn), 0.0f, 1.0f);
}

namespace {
float f32_word(const Archive& a, uint32_t at) {
  uint32_t w = 0;
  a.u32(at, &w);
  float f;
  std::memcpy(&f, &w, 4);
  return f;
}
}  // namespace

// The title screen's background (gmtitle.c, gmTitle_801A1AC0 and fn_801A1498_inline): TtlBg_Top with
// its joint, material and texture animations, seen by ScTitle's camera, lit by its lights, in its fog
// (whose colour also clears the picture: gmTitle_801A18D4). GmTtAll.usd on a US disc, .dat otherwise.
void Menu::load_title(Canvas& c) {
  std::vector<uint8_t> file;
  if (!env_.disc_file || !(env_.disc_file("GmTtAll.usd", file) || env_.disc_file("GmTtAll.dat", file))) return;
  if (!title_archive_.load(std::move(file))) return;
  const Archive& a = title_archive_;
  uint32_t cam = 0, lights = 0, fog = 0, p = 0;
  if (!title_bg_.load(c, a, "TtlBg_Top_joint")) return;
  a.root("TtlBg_Top_animjoint", &title_anim_);
  a.root("TtlBg_Top_matanim_joint", &title_matanim_);
  if (a.root("ScTitle_cam_int1_camera", &cam)) {
    // HSD_CameraDesc: eye and interest (WObjDescs: their position at +4), near, far, fov, aspect.
    if (a.pointer(cam + 0x18, &p)) for (int k = 0; k < 3; ++k) title_eye_[k] = f32_word(a, p + 4 + 4 * (uint32_t)k);
    if (a.pointer(cam + 0x1C, &p)) for (int k = 0; k < 3; ++k) title_interest_[k] = f32_word(a, p + 4 + 4 * (uint32_t)k);
    title_near_ = f32_word(a, cam + 0x28); title_far_ = f32_word(a, cam + 0x2C);
    title_fov_ = f32_word(a, cam + 0x30); title_aspect_ = f32_word(a, cam + 0x34);
    if (!(title_fov_ > 1 && title_fov_ < 170)) title_fov_ = 30;
    if (!(title_aspect_ > 0.1f && title_aspect_ < 10)) title_aspect_ = 4.0f / 3.0f;
    if (!(title_near_ > 0 && title_far_ > title_near_)) { title_near_ = 1; title_far_ = 10000; }
  }
  if (a.root("ScTitle_scene_lights", &lights)) load_light_lists(a, lights, title_lights_);
  if (a.root("ScTitle_fog", &fog)) {
    // HSD_FogDesc: type, (adjustment), start, end, colour.
    uint32_t type = 0, col = 0;
    if (a.u32(fog, &type) && a.u32(fog + 0x10, &col)) {
      title_fog_.type = (int)type;
      title_fog_.start = f32_word(a, fog + 8);
      title_fog_.end = f32_word(a, fog + 12);
      title_fog_.color[0] = (uint8_t)(col >> 24); title_fog_.color[1] = (uint8_t)(col >> 16); title_fog_.color[2] = (uint8_t)(col >> 8);
      title_has_fog_ = true;
    }
  }
  title_ok_ = true;
}

void Menu::draw_title(Canvas& c) const {
  // fn_801A1498_inline asks for frame 130 when the title is not the scene; gmTitle_801A146C then plays
  // it on with loop_settings_1 (end 1330, back to 130).
  const float frame = 130.0f + (float)std::fmod(time_ * 60.0, 1200.0);
  if (title_anim_) apply_anim_joint(title_archive_, title_anim_, frame, title_bg_, false);
  if (title_matanim_) title_bg_.apply_texture_animation(title_archive_, title_matanim_, frame);
  title_bg_.compute();
  const Color fog = title_has_fog_ ? Color(title_fog_.color[0], title_fog_.color[1], title_fog_.color[2]) : Color(38, 38, 38);
  c.rect(0, 0, 640, 480, fog);
  View3D v;
  v.view = View3D::look_at(title_eye_, title_interest_);
  v.fov_y = title_fov_; v.aspect = title_aspect_; v.near_z = title_near_; v.far_z = title_far_;
  if (!title_lights_.empty()) v.lights = &title_lights_;
  if (title_has_fog_) v.fog = &title_fog_;
  title_bg_.draw(c, v);
  c.clear_depth();   // the menu's own 3D (the match, the fighters) is drawn over it
}

bool Menu::load(Canvas& canvas) {
  if (!env_.dol_read || !font_.load(canvas, env_.dol_read)) return false;
  std::vector<uint8_t> file;
  Archive menu;
  if (env_.disc_file && env_.disc_file("MnMaAll.usd", file) && menu.load(std::move(file))) art_.load(canvas, menu);
  load_title(canvas);
  load_stock_icons(canvas);
  if (lobby_page_ >= 0) {
    load_css_portraits(canvas);
    load_smash_logo(canvas);
    tour_.load(canvas, env_.disc_file);
    tour_.load_rumble(canvas, std::move(menu));   // the profiles' Rumble page
  }
  return true;
}

Outcome Menu::update(const Buttons& in, double dt) {
  if (place_rows_) place_rows_();
  time_ += dt;
  started_ = true;
  // The frame's colour: the row's (or the page's Main Menu row's), faded to in 15 frames.
  {
    const Color want = kThemes[theme_index()].light;
    if (!same(want, light_to_)) { light_from_ = light_now_; light_to_ = want; light_k_ = 0.0f; }
    light_k_ = std::min(1.0f, light_k_ + (float)dt / kFade);
    light_now_ = mix(light_from_, light_to_, light_k_);
    const Color tab = kTabColors[std::clamp(replay_tab_, 0, 3)];
    if (!same(tab, tab_to_)) { tab_from_ = tab_now_; tab_to_ = tab; tab_k_ = 0.0f; }
    tab_k_ = std::min(1.0f, tab_k_ + (float)dt / kFade);
    tab_now_ = mix(tab_from_, tab_to_, tab_k_);
  }
  if (cosmetics_page(page_) && page_ != cos_edit_page_) cosmetics_->turn(in, dt, false);   // its preview's model
  // A page turning takes no input (as in Melee) until it has turned.
  if (tr_from_ >= 0 && time_ - tr_since_ >= kTurn) tr_from_ = -1;
  if (tr_from_ >= 0) return Outcome::None;
  // The preview scene of the row under the cursor (a row without one leaves the game where it is).
  if (env_.preview_scene) {
    const Page& here = *pages_[page_];
    if (here.cursor >= 0 && here.cursor < (int)here.items.size() && here.items[(size_t)here.cursor].scene) {
      const std::string want = here.items[(size_t)here.cursor].scene();
      if (!want.empty() && want != scene_shown_) { scene_shown_ = want; env_.preview_scene(want); }
    }
  }
  flash_ = std::max(0.0f, flash_ - (float)dt * 4.0f);
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  if (env_.yougame.tick) env_.yougame.tick();
  auto changed = [this] { if (env_.changed) env_.changed(); };
  // In-game: something needs the game running again now (an online match is about to start).
  if (env_.should_close && env_.should_close()) {
    if (capture_) { env_.controls.capture_cancel(); capture_ = 0; }
    tear_test_ = false;
    if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
    return Outcome::Play;
  }
  if (tear_test_) return update_tear(in);
  if (env_.lobby.music) {   // the lobby page plays the lobby's song (Lobby settings' Lobby music); elsewhere the game's
    std::string song;
    if (page_ == lobby_page_ && lobby_ && env_.lobby.view) {
      const LobbyView v = env_.lobby.view();
      if (v.state == LobbyView::Open) song = v.settings.music;
      if (v.state == LobbyView::Open && song.empty()) song = "*";   // the game's music: this player's own Lobby list picks (Cosmetics > Audio)
      if (lobby_->music_list && lobby_->music_previewing) song = lobby_->music_preview;   // Y in Lobby music's list
    }
    env_.lobby.music(song);
  }
  if (page_ == lobby_page_ && lobby_) return update_lobby(in, dt);
  if (cos_select_page_ >= 0 && page_ == cos_select_page_ && (in.l || in.r)) {   // the other style's tab, the cursor on the same row
    Page& q = *pages_[page_];
    const std::string at = q.cursor >= 0 && q.cursor < (int)q.items.size() ? q.items[(size_t)q.cursor].label : "";
    select_tab_ = 1 - select_tab_;
    build_cosmetics_page(q, page_);
    q.cursor = 0;
    for (int i = 0; i < (int)q.items.size(); ++i) if (q.items[(size_t)i].label == at) q.cursor = i;
    flash_ = 0.5f;
    sound(kSoundMove);
    return Outcome::None;
  }
  g_lobby_home_guests = 0;
  if (audio_page(page_) && cosmetics_ && cosmetics_->typing()) {   // a song's name
    if (cosmetics_->update_typing(in, sound) > 0) {
      cosmetics_audio::library::Song s;
      if (cosmetics_audio::library::find(aud_song_, s)) {
        s.name = cosmetics_->typed();
        aud_note_ = cosmetics_audio::library::set(s) ? "" : "It could not be saved: is the disk full?";
      }
      build_audio_page(*pages_[page_], page_);
    }
    return Outcome::None;
  }
  if (nuc_page_ >= 0 && page_ == nuc_page_) { update_nucleus(in); return Outcome::None; }   // its own screens (nucleus_pages.inc)
  if (update_audio(in)) return Outcome::None;   // its windows, and the bar while a song is made
  if (cosmetics_page(page_) && cosmetics_->typing()) {   // a skin's name
    if (cosmetics_->update_typing(in, sound) > 0) {
      cosmetics::Skin s;
      if (cosmetics::store::find(cos_skin_, s)) {
        s.name = cosmetics_->typed();
        cos_note_ = cosmetics::store::save(s) ? "" : "It could not be saved: is the disk full?";
      }
      build_cosmetics_page(*pages_[page_], page_);
    }
    return Outcome::None;
  }
  if (confirm_open_) {   // the yes/no question takes every press until it is answered
    if (in.left || in.right || in.up || in.down) { confirm_yes_ = !confirm_yes_; flash_ = 0.5f; sound(kSoundMove); }
    if (in.b) { confirm_open_ = false; sound(kSoundBack); }
    else if (in.a) {
      confirm_open_ = false;
      flash_ = 1.0f;
      if (confirm_yes_) { sound(kSoundSelect); if (confirm_action_) confirm_action_(); }
      else sound(kSoundBack);
    }
    return Outcome::None;
  }
  if (page_ == replay_page_ && !combo_state_) return update_replay(in);
  if (page_ == cos_edit_page_ && cosmetics_) {
    const CosmeticsUi::Done d = cosmetics_->update(in, dt, sound);
    if (d == CosmeticsUi::Done::No) return Outcome::None;
    const int back = pages_[page_]->parent;
    std::string note;
    if (d == CosmeticsUi::Done::Saved) {
      const cosmetics::Skin& s = cosmetics_->skin();
      if (!cosmetics::store::save(s)) note = "It could not be saved: is the disk full?";
      else if (cos_new_) { cosmetics::store::use(s.stage, s.subject, cosmetics::store::place_of(s), s.id); cos_skin_ = s.id; }   // made to be worn
    }
    enter(back);
    cos_note_ = note;
    return Outcome::None;
  }
  // Replays still being read come into the list as they are; not under an open filter list.
  if (page_ == replays_page_ && env_.replays.generation && !drop_open_ && env_.replays.generation() != replays_gen_) take_replays(*pages_[page_]);
  if (page_ == folder_page_ && folder_shown_ != folder_at_) build_folder_page(*pages_[page_]);
  // On the replay list, X opens the highlighted replay's statistics (A will play it, once the
  // launcher plays replays; until then A opens them too).
  // The browser: Z moves between the filters and the list; the filters take the controls while they
  // have the cursor.
  if (page_ == replays_page_ && browser(*pages_[page_]) && !combo_state_) {
    const bool z = (in.pad & 0x0010) && !(last_pad_ & 0x0010);
    last_pad_ = in.pad;
    if (z && !drop_open_) { filter_focus_ = !filter_focus_; if (env_.sound) env_.sound(kSoundMove); return Outcome::None; }
    if (filter_focus_ || drop_open_) return update_filters(in);
  } else {
    last_pad_ = in.pad;
  }
  if (page_ == replays_page_ && in.x && !combo_state_) {
    const int k = replay_row(*pages_[page_]);
    if (k >= 0) { if (env_.sound) env_.sound(kSoundSelect); open_replay((size_t)k); return Outcome::None; }
  }
  // Y plays the highlighted replay in the logging player.
  // Y stars the highlighted replay (the replay player is on the replay's own page).
  if (page_ == replays_page_ && in.y && !combo_state_ && !filter_focus_ && !drop_open_) {
    const int k = replay_row(*pages_[page_]);
    if (k >= 0) { toggle_star((size_t)k); return Outcome::None; }
  }
  Page& p = *pages_[page_];
  // Recording a button combination: everything let go, then what is held together until all of it
  // is let go again. Esc, or five seconds with nothing pressed, cancels.
  if (combo_state_) {
    const uint16_t held = in.pad & 0x1F7F;
    auto stop = [&](int s) { combo_state_ = 0; combo_target_ = nullptr; sound(s); };
    if (in.escape) { stop(kSoundBack); return Outcome::None; }
    if (combo_state_ == 1) {
      if (!held) { combo_state_ = 2; combo_time_ = time_; }
    } else if (combo_state_ == 2) {
      if (held) { combo_state_ = 3; combo_peak_ = held; }
      else if (time_ - combo_time_ > 5.0) stop(kSoundBack);
    } else {
      combo_peak_ |= held;
      if (!held) {
        // The menu's combination must not be one button the game itself uses (A alone would open the
        // menu on every jab); a D-pad direction alone is fine.
        const uint16_t peak = combo_peak_;
        const bool single = (peak & (peak - 1)) == 0;
        if (combo_menu_rules_ && single && !(peak & 0x000F)) {
          combo_error_ = "One button the game uses would open the menu all the time: hold two together, or a D-pad direction.";
          combo_error_time_ = time_;
          stop(kSoundError);
        } else {
          *combo_target_ = peak;
          combo_error_.clear();
          stop(kSoundSelect);
          flash_ = 1.0f;
          changed();
        }
      }
    }
    return Outcome::None;
  }
  // Rebinding: wait for every button to be let go, then listen on the port's device for up to
  // eight seconds. The menu takes no input meanwhile (the press is the binding).
  if (capture_) {
    ControlsAccess& ca = env_.controls;
    if (capture_ == 1) {
      if (!in.any) { ca.capture_begin(controls_port_); capture_ = 2; capture_time_ = time_; }
      return Outcome::None;
    }
    const int r = ca.capture_poll(controls_port_, capture_action_);
    if (r == 0 && time_ - capture_time_ > 8.0) { ca.capture_cancel(); capture_ = 0; sound(kSoundBack); }
    else if (r != 0) {
      capture_ = 0;
      if (r > 0) { changed(); sound(kSoundSelect); flash_ = 1.0f; } else sound(kSoundBack);
    }
    return Outcome::None;
  }
  // The AI pages follow the model list: a download's progress, a list fetched again.
  if ((page_ == ai_page_ || page_ == downloads_page_ || page_ == mine_page_) && env_.ai.generation &&
      (env_.ai.generation() != p.built || (page_ == ai_page_ && p.built_model != ai_models_key(settings_)))) {
    if (page_ == ai_page_) build_ai_page(p);
    else if (page_ == downloads_page_) build_downloads_page(p);
    else build_mine_page(p);
  }
  if (cosmetics_page(page_) && cos_built_ != cosmetics::store::generation()) build_cosmetics_page(p, page_);
  if (audio_page(page_) && (aud_built_ != cosmetics_audio::library::generation() || aud_lists_built_ != cosmetics_audio::lists::generation() || aud_sfx_built_ != cosmetics_audio::sfx::generation())) build_audio_page(p, page_);
  const int n = (int)p.items.size();
  if (n == 0) { if (in.b && p.parent >= 0) { sound(kSoundBack); return leave(); } return Outcome::None; }
  if (in.up || in.down) { left_page_ = page_; left_row_ = p.cursor; left_since_ = time_; }
  if (in.up) { p.cursor = (p.cursor + n - 1) % n; flash_ = 0.5f; sound(kSoundMove); ai_confirm_.clear(); }
  if (in.down) { p.cursor = (p.cursor + 1) % n; flash_ = 0.5f; sound(kSoundMove); ai_confirm_.clear(); }
  {
    const int vis = visible_rows(p);
    if (p.cursor < p.scroll) p.scroll = p.cursor;
    if (p.cursor >= p.scroll + vis) p.scroll = p.cursor - vis + 1;
  }
  Item& item = p.items[p.cursor];
  if (!item.lock_value().empty() && (in.left || in.right || in.a)) { sound(kSoundError); return Outcome::None; }
  if (item.kind == Item::Choice && (in.left || in.right)) {
    const int count = (int)item.choices.size();
    const int now = item.get(), next = std::clamp(now + (in.right ? 1 : -1), 0, count - 1);
    if (next != now) { item.set(next); flash_ = 0.6f; changed(); sound(kSoundMove); }
    else sound(kSoundError);
  }
  if (in.a) {
    flash_ = 1.0f;
    switch (item.kind) {
      case Item::Link:
        sound(kSoundSelect);
        // Changes made on this page are written before its subpage opens (entering one starts afresh).
        if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
        enter(item.link);
        return Outcome::None;
      case Item::Action: {
        if (!item.act) { sound(kSoundError); return Outcome::None; }   // a row that only shows something
        sound(kSoundSelect);
        const Outcome o = item.act ? item.act() : Outcome::None;
        // After the call: rebuilding the rows destroys the item whose function just ran.
        if (rebuild_buttons_) { rebuild_buttons_ = false; changed(); build_buttons_page(p); }
        return o;
      }
      case Item::Choice: {
        if (item.combo) {
          combo_state_ = 1;
          combo_target_ = item.combo;
          combo_menu_rules_ = item.combo_menu;
          combo_peak_ = 0;
          combo_time_ = time_;
          sound(kSoundSelect);
          return Outcome::None;
        }
        if (item.link >= 0) {
          if (page_ == ai_page_) ai_pick_port_ = p.cursor;   // the AI page's first rows are the ports
          else controls_port_ = p.cursor;
          sound(kSoundSelect);
          if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
          enter(item.link);
          return Outcome::None;
        }
        const int count = (int)item.choices.size();
        item.set((item.get() + 1) % count);
        changed();
        sound(kSoundMove);
        return Outcome::None;
      }
    }
  }
  if (in.b && page_ == folder_page_ && !folder_at_.empty()) {   // out of a folder, into the one it is in; from the drives, back to the settings
    const std::filesystem::path at = std::filesystem::u8path(folder_at_), up = at.parent_path();
    folder_at_ = up.empty() || up == at ? std::string() : up.u8string();
    folder_note_.clear();
    sound(kSoundBack);
    return Outcome::None;
  }
  if (in.b && p.parent >= 0) { sound(kSoundBack); return leave(); }
  if (in.start || (in.b && env_.in_game)) {
    sound(in.start ? kSoundSelect : kSoundBack);
    // Start plays from anywhere; settings that need the renderer again restart into the game.
    if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
    if (!env_.in_game && restart_key(settings_) != restart_snapshot_) { restart_to_play_ = true; return Outcome::Restart; }
    return Outcome::Play;
  }
  // The cursor glides to its row.
  const Page& now = *pages_[page_];
  const float target = geo_row_top(list_geo(now.wide, browser(now)), now.cursor - now.scroll, (size_t)visible_rows(now));
  cursor_y_ += (target - cursor_y_) * std::min(1.0f, (float)dt * 18.0f);
  return Outcome::None;
}

// ---------------------------------------------------------------- the tear test
namespace {
constexpr int kSpikes[] = {0, 2, 4, 6, 8, 12};                  // ms of extra work, once a second
constexpr double kQuantiles[] = {0.95, 0.98, 0.99, 0.995};
constexpr int kTearRows = 5;
int quantile_index(double q) {
  int best = 0;
  for (int i = 0; i < 4; ++i) if (std::fabs(kQuantiles[i] - q) < std::fabs(kQuantiles[best] - q)) best = i;
  return best;
}
}  // namespace

// Up and down pick a row, left and right change it (at once, on the beam), A counts from zero, B leaves.
Outcome Menu::update_tear(const Buttons& in) {
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  ++tear_frame_;
  app::CrtSettings& c = settings_.crt;
  if (in.b || in.start) {
    tear_test_ = false;
    sound(kSoundBack);
    if (settings_key(settings_) != save_snapshot_ && env_.save) { env_.save(); save_snapshot_ = settings_key(settings_); }
    return Outcome::None;
  }
  if (in.up) { tear_row_ = (tear_row_ + kTearRows - 1) % kTearRows; sound(kSoundMove); }
  if (in.down) { tear_row_ = (tear_row_ + 1) % kTearRows; sound(kSoundMove); }
  if (in.a) { if (env_.tear.reset) env_.tear.reset(); flash_ = 1.0f; sound(kSoundSelect); }
  if (in.left || in.right) {
    const int d = in.right ? 1 : -1;
    auto step = [d](int& v, int lo, int hi) { const int n = std::clamp(v + d, lo, hi); const bool moved = n != v; v = n; return moved; };
    bool moved = false;
    switch (tear_row_) {
      case 0: moved = step(c.top_overscan, 0, 20); break;
      case 1: moved = step(c.bottom_overscan, 0, 20); break;
      case 2: moved = step(c.flip_delay, 0, 12); break;
      case 3: { int i = quantile_index(c.quantile); moved = step(i, 0, 3); c.quantile = kQuantiles[i]; break; }
      default: moved = step(tear_spike_, 0, (int)(sizeof kSpikes / sizeof kSpikes[0]) - 1); break;
    }
    if (moved) {
      if (tear_row_ < 4 && env_.tear.apply) env_.tear.apply();
      if (env_.changed) env_.changed();
      sound(kSoundMove);
    } else sound(kSoundError);
  }
  // A load spike: this frame's work runs long, as a heavy game frame would, once a second. The budget
  // covers it or not by its share (98% leaves out about one frame in fifty): the flip lands late and
  // tears where the yellow marks show.
  if (kSpikes[tear_spike_] && tear_frame_ % 60 == 0 && env_.tear.work) env_.tear.work(kSpikes[tear_spike_]);
  return Outcome::None;
}

void Menu::draw_tear(Canvas& c) const {
  TearInfo info;
  const bool live = env_.tear.info && env_.tear.info(info) && info.active_lines > 0;
  const app::CrtSettings& s = settings_.crt;
  const float ly = live ? 480.0f / (float)info.active_lines : 2.0f;   // picture rows per field line
  // Bars moving 8 pixels each frame over the whole height: a flip inside the picture breaks them
  // sideways at the line it happened on.
  const int gap = 80, bar = 16, offset = (int)((tear_frame_ * 8) % gap);
  for (int x = offset - gap; x < 640; x += gap) c.rect((float)x, 0, (float)(x + bar), 480, kWhite);
  // The hidden lines in red; the first line the TV must show past them in green.
  const Color red(230, 30, 30), green(60, 240, 90), yellow(255, 220, 0);
  const int top = live ? info.top_hidden : s.top_overscan, bottom = live ? info.bottom_hidden : s.bottom_overscan;
  if (top > 0) c.rect(0, 0, 640, top * ly, red);
  c.rect(0, top * ly, 640, (top + 1) * ly, green);
  if (bottom > 0) c.rect(0, 480 - bottom * ly, 640, 480, red);
  c.rect(0, 480 - (bottom + 1) * ly, 640, 480 - bottom * ly, green);
  // Where the last late flip tore, when it was in sight: marks at both edges.
  if (live && info.last_tear_line >= 0) {
    const float y = info.last_tear_line * ly;
    c.rect(0, y - ly, 48, y + ly, yellow);
    c.rect(592, y - ly, 640, y + ly, yellow);
  }
  // The panel.
  const float x0 = 96, y0 = 110, x1 = 544, y1 = 380;
  c.rect(x0, y0, x1, y1, Color(0, 0, 28));
  c.rect(x0, y0, x1, y0 + 2, kFrame);
  c.rect(x0, y1 - 2, x1, y1, kFrame);
  text(c, x0 + 16, y0 + 8, 22.0f, kWhite, "Tear-line test", 0.2f);
  char v[5][48];
  std::snprintf(v[0], sizeof v[0], "%d lines", top);
  std::snprintf(v[1], sizeof v[1], "%d lines", bottom);
  std::snprintf(v[2], sizeof v[2], "%d lines", live ? info.flip_wait : s.flip_delay);
  std::snprintf(v[3], sizeof v[3], "%g%%", kQuantiles[quantile_index(s.quantile)] * 100.0);
  if (kSpikes[tear_spike_]) std::snprintf(v[4], sizeof v[4], "%d ms each second", kSpikes[tear_spike_]);
  else std::snprintf(v[4], sizeof v[4], "Off");
  static const char* labels[kTearRows] = {"Top hidden lines", "Bottom hidden lines", "Flip wait", "Frame budget", "Load spikes"};
  for (int i = 0; i < kTearRows; ++i) {
    const float y = y0 + 42 + 21.0f * (float)i;
    const bool on = i == tear_row_;
    if (on) c.hgradient(x0 + 8, y - 2, x1 - 8, y + 18, kCursor.alpha(0.35f + 0.3f * flash_), kCursor.alpha(0.0f));
    text(c, x0 + 20, y, 15.0f, on ? kCursor : kLabel, labels[i]);
    text(c, x1 - 20 - text_width(v[i], 15.0f), y, 15.0f, kValue, v[i]);
  }
  char line1[128], line2[128];
  if (live) {
    std::snprintf(line1, sizeof line1, "%ld frames   %ld late   %ld torn where seen", info.frames, info.late, info.visible_tears);
    if (info.last_tear_line >= 0)
      std::snprintf(line2, sizeof line2, "Budget %.1f ms from line %d   last tear at line %d", info.budget_ms, info.start_line, info.last_tear_line);
    else
      std::snprintf(line2, sizeof line2, "Budget %.1f ms from line %d   flips wait %.1f ms", info.budget_ms, info.start_line, info.mean_wait_ms);
  } else {
    std::snprintf(line1, sizeof line1, "CRT mode is not running.");
    line2[0] = 0;
  }
  text(c, x0 + 20, y0 + 152, 13.0f, kWhite, line1);
  text(c, x0 + 20, y0 + 172, 13.0f, kWhite, line2);
  text(c, x0 + 20, y0 + 198, 12.0f, Color(200, 200, 220), "Red must not show on the TV, and green must.", 0.0f, false);
  text(c, x0 + 20, y0 + 214, 12.0f, Color(200, 200, 220), "A sideways break in the white bars is a tear.", 0.0f, false);
  text(c, x0 + 20, y0 + 240, 12.0f, Color(170, 170, 200), "Left Right  Change     A  Reset counts     B  Back", 0.0f, false);
}

// ---------------------------------------------------------------- drawing
float Menu::text_width(const std::string& s, float px) const { return font_.width(s.c_str(), px); }

void Menu::text(Canvas& c, float x, float y, float px, Color color, const std::string& s, float skew, bool shadow) const {
  if (shadow) font_.draw(c, x + px * 0.07f, y + px * 0.07f, px, kShadow.alpha(0.7f * color.a / 255.0f), s.c_str(), skew * lean_);
  font_.draw(c, x, y, px, color, s.c_str(), skew * lean_);
}

void Menu::draw_background(Canvas& c) const {
  if (title_ok_) {
    draw_title(c);
    // Dimmed so the menus over it stay easy to read.
    c.rect(0, 0, 640, 480, Color(0, 0, 0, 128));
    return;
  }
  const float t = (float)time_;
  c.gradient(0, 0, 640, 480, Color(10, 14, 54), Color(1, 2, 14));
  // Far away: the rotating ring and the big letters.
  if (art_.ring) {
    const float cx = 470, cy = 190, r = 230, a = t * 0.12f;
    Vertex2D v[4];
    for (int i = 0; i < 4; ++i) {
      const float ang = a + kPi * 0.25f + i * kPi * 0.5f;
      v[i] = {cx + std::cos(ang) * r * 1.414f, cy + std::sin(ang) * r * 1.414f, (i == 1 || i == 2) ? 1.0f : 0.0f,
              (i >= 2) ? 1.0f : 0.0f, Color(78, 133, 179, 46)};
    }
    c.quad(v, &art_.ring, Blend::Modulate);
  }
  for (int i = 0; i < 5; ++i) {
    if (!art_.letters[i]) continue;
    const float x = 60.0f + i * 112.0f + std::sin(t * 0.3f + i) * 10.0f, y = 120.0f + std::sin(t * 0.4f + i * 1.7f) * 14.0f;
    c.image(art_.letters[i], x, y, x + 120, y + 120, 0, 0, 1, 1, Color(102, 102, 179, 34), Blend::Modulate);
  }
  // Light streaks rising, and the "SmashBrothers" ribbons.
  if (art_.streak) {
    static const Color tints[] = {Color(78, 133, 179), Color(51, 51, 179), Color(111, 118, 179), Color(0, 88, 179), Color(154, 134, 244)};
    for (int i = 0; i < 26; ++i) {
      const float seed = std::fmod(i * 0.61803f, 1.0f);
      const float speed = 18.0f + seed * 40.0f, h = 60.0f + seed * 90.0f;
      const float x = std::fmod(i * 97.0f + 13.0f, 640.0f);
      const float y = 520.0f - std::fmod(t * speed + i * 53.0f, 640.0f);
      c.image(art_.streak, x, y, x + 5, y + h, 0, 0, 1, 1, tints[i % 5].alpha(0.55f), Blend::Modulate);
    }
  }
  if (art_.glow)
    for (int i = 0; i < 9; ++i) {
      const float x = std::fmod(i * 173.0f + 40.0f, 620.0f), y = 40.0f + std::fmod(i * 131.0f, 300.0f);
      const float k = 0.5f + 0.5f * std::sin(t * 1.3f + i * 2.1f), s = 30.0f + 30.0f * k;
      c.image(art_.glow, x - s, y - s, x + s, y + s, 0, 0, 1, 1, Color(51, 51, 179, (uint8_t)(90 * k)), Blend::Modulate);
    }
  if (art_.ribbon) {
    const float w = 192.0f * 1.3f, h = 20.0f * 1.3f;
    const float off = std::fmod(t * 22.0f, w);
    for (float x = -off; x < 640; x += w) c.image(art_.ribbon, x, 6, x + w, 6 + h, 0, 0, 1, 1, Color(128, 128, 179, 60), Blend::Modulate);
    const float off2 = std::fmod(t * 15.0f, w);
    for (float x = -w + off2; x < 640; x += w) c.image(art_.ribbon, x, 318, x + w, 318 + h, 0, 0, 1, 1, Color(102, 102, 179, 40), Blend::Modulate);
  }
}

void Menu::draw_list(Canvas& c, const Page& p, bool frame, int rows, float k) const {
  const int n = visible_rows(p);   // rows on screen; p.scroll is the first item shown
  const ListGeo g = list_geo(p.wide, browser(p));
  const float x0 = g.x0, x1 = g.x1, rh = geo_row_height(g, (size_t)n);
  // The rows stay still (Melee's bob 0.6 pixels over 48 frames; left out at the user's request).
  auto row_y = [&](int i) { return geo_row_top(g, i, (size_t)n); };
  const bool here = &p == pages_[page_].get();
  const float now = (float)time_;
  const float bottom = row_y(g.fixed ? g.rows : n) + kListBottom;
  // A wide page's column titles, small, above the frame.
  const float rx0 = x0 + 10, rx1 = x1 - 10;   // the rows' plates
  if (frame && p.wide && p.headers.size() == 3) {
    const float right = rx1 - 12, hp = 12.0f, hy = g.top - 15.0f;
    const Color hc = kLabel.alpha(0.8f);
    const float edges[3] = {right - kColDelay, right - kColVersion, right};
    for (int j = 0; j < 3; ++j) text(c, edges[j] - text_width(p.headers[(size_t)j], hp), hy, hp, hc, p.headers[(size_t)j], 0.1f);
  }
  // The frame: rounded, its edge in the colour of the page's Main Menu row with a glow around it
  // (Melee lights its menu frame with the item's colour), a thin lighter line inside, dark within.
  // The replay browser's column titles.
  if (frame && browser(p)) {
    const float right = rx1 - 12, hp = 12.0f, hy = g.top - 15.0f;
    const Color hc = kLabel.alpha(0.8f);
    text(c, rx0 + 16 + 40, hy, hp, hc, "Players", 0.1f);   // after the stage's tag
    text(c, right - kBrowserColDate - text_width("Date", hp), hy, hp, hc, "Date", 0.1f);
    text(c, right - text_width("Length", hp), hy, hp, hc, "Length", 0.1f);
  }
  if (frame) frame_box(c, x0, g.top, x1, bottom, 14.0f, 5.0f, scaled(light_now_, 0.93f), Color(6, 4, 20, 184));
  if (rows < 0) return;   // the frame alone
  for (int i = 0; i < n; ++i) {
    const int index = p.scroll + i;
    const Item& it = p.items[(size_t)index];
    const bool sel = index == p.cursor;
    const float ry = row_y(i), y = ry + 1, h = rh - 2, cy = y + h * 0.5f;
    // Turning: the row is drawn where the drum has it, scaled and leaning.
    if (rows != 0) {
      const float rcx = (x0 + x1) * 0.5f, rcy = row_y(i) + rh * 0.5f;
      float q[3];
      drum(rcx, rcy, rows == 1, k, q);
      const float lean = rows == 1 ? -0.5f * k : -1.0f * (1.0f - k);
      const float squash = rows == 1 ? 1.0f - 0.45f * k : 1.0f - 0.5f * (1.0f - k);
      c.set_transform(Xform2D::place(rcx, rcy, q[0], q[1], q[2], q[2] * squash, lean));
    }
    const float cap_x = rx1 - h * 0.6f, cap_r = h * 0.36f;
    if (sel) {
      // The selected row: Melee's gold plate, pointed at the left, with the ring at its right end.
      const std::vector<Pt> plate = {{rx0 + 10, y}, {cap_x, y}, {cap_x, y + h}, {rx0 + 10, y + h}, {rx0, cy}};
      const std::vector<Pt> halo = {{rx0 + 8, y - 6}, {cap_x + 6, y - 6}, {cap_x + 6, y + h + 6}, {rx0 + 8, y + h + 6}, {rx0 - 8, cy}};
      fill(c, halo, Color(255, 190, 40, 70 + (uint8_t)(flash_ * 80)), Color(255, 190, 40, 70 + (uint8_t)(flash_ * 80)), y, y + h, Blend::Glow);
      fill(c, plate, Color(255, 226, 122), Color(224, 164, 0), y, y + h);
      for (size_t j = 0; j < plate.size(); ++j) line(c, plate[j], plate[(j + 1) % plate.size()], 2.0f, Color(203, 152, 50));
      disc(c, cap_x, cy, cap_r, kCursor);
      ring(c, cap_x, cy, cap_r, 2.5f, Color(203, 152, 50));
      ring(c, cap_x, cy, cap_r * 0.4f, 2.0f, Color(58, 38, 0));
      // On the cap, as on Melee's: a glow pulsing every 100 frames (alpha 25..203), a cyan ring
      // (104), and a ripple shrinking into it for 57 of every 96 frames.
      const float pulse = (114.0f + 89.0f * std::cos(2.0f * kPi * (now - 0.1f) / kPulse)) / 255.0f;
      ring(c, cap_x, cy, cap_r + 6, 3.0f, Color(255, 249, 127).alpha(pulse * 0.55f), Blend::Glow);
      ring(c, cap_x, cy, cap_r + 11, 2.0f, Color(153, 255, 255).alpha(104.0f / 255.0f * 0.5f), Blend::Glow);
      const float ph = std::fmod(now, kRipple);
      if (ph < kRippleIn) {
        const float u = ph / kRippleIn;
        ring(c, cap_x, cy, (cap_r + 30) * (1.0f - u), 2.0f, Color(178, 229, 255).alpha(0.25f + 0.35f * u), Blend::Glow);
      }
    } else if (rows == 0 && here && left_page_ == page_ && left_row_ == index) {
      // The row the cursor left: a cyan light fading from 74 by 1.5 a frame (about 50 frames).
      const float a = (74.0f - 90.0f * (float)(time_ - left_since_)) / 255.0f;
      if (a > 0) {
        const std::vector<Pt> r4 = {{rx0 + 2, y}, {cap_x, y}, {cap_x, y + h}, {rx0 + 2, y + h}};
        fill(c, r4, Color(153, 255, 255).alpha(a * 0.35f), Color(153, 255, 255).alpha(a * 0.35f), y, y + h, Blend::Glow);
      }
    }
    const float px = std::min(20.0f, h * 0.74f);
    const float ty = cy - px * 0.5f;
    const bool grey = !it.lock_value().empty();
    const bool listening = sel && capture_ && it.bind_action == capture_action_;
    const bool recording = sel && combo_state_ && it.combo && it.combo == combo_target_;
    const std::string value = listening ? (std::fmod(time_, 0.6) < 0.3 ? "Press a button" : "")
                              : recording ? (combo_state_ == 3 ? app::menu_buttons_label(combo_peak_) : std::fmod(time_, 0.6) < 0.3 ? "Hold" : "")
                              : it.current();
    const Color label_c = grey ? Color(130, 130, 150, 220) : sel ? Color(20, 12, 0) : kLabel;
    const Color value_c = grey ? Color(150, 150, 165, 220) : sel ? Color(40, 24, 0) : kValue;
    const bool arrows = sel && it.kind == Item::Choice && !grey && !listening && !recording && !it.combo;
    // The value's right edge: before the cap on the selected plate (with room for its arrows).
    const float right = sel ? cap_x - cap_r - (arrows ? 20.0f : 8.0f) : rx1 - 12;
    // A label too long for its row ends in "...": it leaves the value at least the room it needs at
    // its smallest (a wide page's label stops before the columns).
    const float lx = rx0 + 16;
    float label_room = right - lx;
    const bool columns = p.wide && !it.cols.empty();
    if (columns) label_room -= kColDelay + 44;   // the delay column's own width too
    else if (!value.empty()) label_room -= std::min(text_width(value, 11.0f), 48.0f) + 6;
    std::string label = it.label_fn ? it.label_fn() : it.label;
    if (text_width(label, px) > label_room) {
      while (label.size() > 1 && text_width(label + "...", px) > label_room) label.pop_back();
      while (!label.empty() && (label.back() == ' ' || label.back() == '/')) label.pop_back();
      label += "...";
    }
    if (!it.left.empty() && it.replay >= 0 && browser(p)) {
      draw_browser_row(c, it, sel, lx, rx1 - 12 - kBrowserColDate, cy, px);
    } else if (!it.left.empty()) {
      // A replay: the stage's tag, then "Fox vs Marth" with a crown before the winner.
      float x = lx;
      const float cpx = px * 0.62f, cw = std::max(30.0f, text_width(it.chip, cpx) + 8);
      fill(c, rounded(x, ty + 1, x + cw, ty + px - 1, 3.0f, 3), it.chip_color.alpha(sel ? 1.0f : 0.8f), it.chip_color.alpha(sel ? 1.0f : 0.8f), 0, 1);
      text(c, x + (cw - text_width(it.chip, cpx)) * 0.5f, ty + (px - cpx) * 0.5f, cpx, kWhite, it.chip, 0.0f, false);
      x += cw + 6;
      const float npx = px * 0.85f, ny = ty + (px - npx) * 0.5f;
      const Color nc = sel ? Color(20, 12, 0) : kLabel;
      auto crown = [&](float cx) {   // three points over a band
        const float top = ny + 1, base = ny + npx * 0.62f, cband = ny + npx * 0.8f;
        const Color g = sel ? Color(120, 70, 0) : Color(255, 200, 40);
        c.rect(cx, base, cx + 10, cband, g);
        for (int j = 0; j < 3; ++j) {
          const float px0 = cx + j * 4.0f - (j == 2 ? 2.0f : 0.0f);
          const Vertex2D v[4] = {{px0, base, 0, 0, g}, {px0 + 1.0f, top + (j == 1 ? 0.0f : 2.0f), 0, 0, g},
                                 {px0 + 3.0f, top + (j == 1 ? 0.0f : 2.0f), 0, 0, g}, {px0 + 4.0f, base, 0, 0, g}};
          c.quad(v, nullptr, Blend::Solid);
        }
      };
      const float room = right - x - (value.empty() ? 0.0f : text_width(value, 11.0f) + 10.0f);
      std::string l = it.left, r = it.right;
      auto width = [&] { return (it.crown >= 0 ? 13.0f : 0.0f) + text_width(l, npx) + text_width(" vs ", npx * 0.8f) + text_width(r, npx); };
      while (width() > room && (l.size() > 3 || r.size() > 3)) { if (l.size() >= r.size()) l.pop_back(); else r.pop_back(); }
      if (it.crown == 0) { crown(x); x += 13; }
      text(c, x, ny, npx, nc, l, 0.15f, !sel); x += text_width(l, npx);
      text(c, x, ny + npx * 0.15f, npx * 0.8f, sel ? Color(80, 50, 0) : kLabel.alpha(0.6f), " vs ", 0.1f, !sel); x += text_width(" vs ", npx * 0.8f);
      if (it.crown == 1) { crown(x); x += 13; }
      text(c, x, ny, npx, nc, r, 0.15f, !sel);
    } else {
      text(c, lx, ty, px, label_c, label, 0.18f, !sel);
    }
    if (p.wide) {
      const float edges[2] = {right - kColDelay, right - kColVersion};
      for (size_t j = 0; j < it.cols.size() && j < 2; ++j) {
        const float cpx = px * 0.85f;
        text(c, edges[j] - text_width(it.cols[j], cpx), ty + (px - cpx) * 0.6f, cpx, sel ? Color(40, 24, 0) : kLabel.alpha(0.85f), it.cols[j], 0.12f, !sel);
      }
    }
    if (!value.empty()) {
      // As large as fits beside the label, down to 11 pixels; then cut short. One size for every value
      // of a row, so stepping through them does not make the text jump: the size that fits them all,
      // unless one is so long that would make the rest small; such a value shrinks on its own.
      const float room = columns ? kColVersion - 24.0f : right - (lx + text_width(label, px) + 14);
      float vpx = px * 0.85f;
      if (it.kind == Item::Choice && it.lock_value().empty() && !listening) {
        auto all_fit = [&](float sz) {
          for (const auto& ch : it.choices) if (text_width(ch, sz) > room) return false;
          return true;
        };
        while (vpx > 13.0f && !all_fit(vpx)) vpx -= 0.5f;
      }
      while (vpx > 11.0f && text_width(value, vpx) > room) vpx -= 0.5f;
      std::string shown = value;
      while (text_width(shown, vpx) > room && shown.size() > 4) shown = shown.substr(0, shown.size() - 4) + "...";
      const float w = text_width(shown, vpx);
      text(c, right - w, cy - vpx * 0.5f, vpx, value_c, shown, 0.12f, !sel);
      if (arrows) {
        // Left and right change it: arrows either side, dim where it cannot go further.
        const int at = it.get(), last = (int)it.choices.size() - 1;
        arrow(c, right - w - 14, cy, 10, false, Color(90, 50, 0).alpha(at > 0 ? 1.0f : 0.3f));
        arrow(c, right + 6, cy, 10, true, Color(90, 50, 0).alpha(at < last ? 1.0f : 0.3f));
      }
    } else if (it.kind == Item::Link || it.link >= 0) {
      // A chevron for rows that open a page.
      const float ch = std::min(16.0f, h * 0.55f);
      chevron(c, right - ch * 0.45f - 2.0f, cy, ch, sel ? Color(26, 16, 0) : kValue, !sel);
    }
    if (rows != 0) c.set_transform(Xform2D());
  }
  // More rows than fit: a thin bar on the frame's right with the part shown.
  if (!frame || (int)p.items.size() <= n) return;
  const float top = row_y(0), len = rh * (float)n, bx = x1 - 7;
  c.rect(bx, top, bx + 3, top + len, Color(255, 255, 255, 30));
  const float t0 = top + len * (float)p.scroll / (float)p.items.size(), t1 = top + len * (float)(p.scroll + n) / (float)p.items.size();
  c.rect(bx, t0, bx + 3, t1, kValue);
}

void Menu::draw_preview(Canvas& c, const Page& p) const {
  if (cosmetics_page(page_) || audio_page(page_)) {
    const Color tint = kThemes[theme_index()].panel;
    const float x1 = kPreviewX + kPreviewW, y1 = kPreviewY + kPreviewH;
    frame_box(c, kPreviewX, kPreviewY, x1, y1, 10.0f, 3.0f, tint.alpha(0.85f), Color(10, 10, 26, 235), 10.0f);
    if (audio_page(page_) || (page_ == cos_page_ && aud_page_ >= 0 && p.cursor == 2)) draw_audio_window(c, p, kPreviewX + 2, kPreviewY + 2, x1 - 2, y1 - 2);
    else draw_cosmetics_window(c, p, kPreviewX + 2, kPreviewY + 2, x1 - 2, y1 - 2);
    frame_edge(c, kPreviewX, kPreviewY, x1, y1, 10.0f, 4.0f, tint);
    return;
  }
  // The preview window and its picture.
  const bool in_browser = browser(p);
  const float x0 = in_browser ? kBrowserWinX : kPreviewX, y0 = in_browser ? kBrowserWinY : kPreviewY;
  const float x1 = x0 + (in_browser ? kBrowserWinW : kPreviewW), y1 = y0 + (in_browser ? kBrowserWinH : kPreviewH);
  // Tinted with the page's Main Menu row's colour (in Melee a konst colour, changed at once).
  const Color tint = kThemes[theme_index()].panel;
  frame_box(c, x0, y0, x1, y1, 10.0f, 3.0f, tint.alpha(0.85f), tint.alpha(0.16f), 10.0f);
  const Item& item = p.items[p.cursor];
  // The main page shows each page's picture; a settings page shows its own. Over the running game,
  // the game itself.
  const Texture* pic = p.preview;
  if (p.name == "main" && item.kind == Item::Link) pic = pages_[item.link]->preview;
  if (env_.live) {
    pic = nullptr;
    const Texture game = Canvas::game_picture();
    const float iw = x1 - x0 - 14, ih = y1 - y0 - 14;
    const float k = std::min(iw / 640.0f, ih / 480.0f);
    const float w = 640.0f * k, h = 480.0f * k, px = x0 + (x1 - x0 - w) * 0.5f, py = y0 + (y1 - y0 - h) * 0.5f;
    c.rect(px - 1, py - 1, px + w + 1, py + h + 1, Color(0, 0, 0, 200));
    c.image(game, px, py, px + w, py + h, 0, 0, 1, 1, Color(), Blend::Modulate);
  }
  if (page_ == replays_page_ && !env_.live && replay_row(p) >= 0) {
    pic = nullptr;
    draw_list_match(c, p, x0, y0, x1, y1);
    // The window's edge over the match, so the match sits behind the window.
    frame_edge(c, x0, y0, x1, y1, 10.0f, 4.0f, tint);
  }
  if (pic && *pic) {
    const float iw = x1 - x0 - 28, ih = y1 - y0 - 28;
    const float k = std::min(iw / pic->width, ih / pic->height);
    const float w = pic->width * k, h = pic->height * k, px = x0 + (x1 - x0 - w) * 0.5f, py = y0 + (y1 - y0 - h) * 0.5f;
    c.image(*pic, px, py, px + w, py + h, 0, 0, 1, 1, kPreviewArt.alpha(0.75f), Blend::Modulate);
  }
}

void Menu::draw_description(Canvas& c, const Page& p, const float* rect) const {
  const float x0 = rect ? rect[0] : kBoxX, y0 = rect ? rect[1] : kBoxY, x1 = rect ? rect[2] : kBoxX + kBoxW, y1 = rect ? rect[3] : kBoxY + kBoxH;
  // A rounded grey box.
  frame_box(c, x0, y0, x1, y1, 12.0f, 3.0f, kBox, Color(6, 4, 20, 199), 0.0f);
  const Item& item = p.items[p.cursor];
  const std::string description = capture_ ? "Press the button to use for " + item.label + ". Esc cancels." :
                           combo_state_ ? std::string("Hold the buttons together on any controller, then let go. Esc cancels.") :
                           (item.combo && !combo_error_.empty() && time_ - combo_error_time_ < 4.0) ? combo_error_ :
                           (page_ == replays_page_ && !list_message_.empty() && time_ - list_message_time_ < 6.0) ? list_message_ :
                           (item.locked && !item.locked().empty() && !item.describe) ? std::string("Set by CRT mode while it is on. Turn CRT mode off on the CRT page to change it.") :
                           item.needs_restart ? std::string("Needs the game started again: change it in the menu before you play (Quit, then start the game).") :
                           (item.describe ? item.describe() : item.description) +
                               (item.on_resume ? std::string(" Takes effect when you go back to the game.") : std::string());
  // The text inside the border, below the striped tab, above the controls line. The largest size at
  // which it fits in two lines, or three smaller ones; past that it is cut short.
  // In a panel: narrower margins, and the controls one to a line at the bottom.
  const char* hint = page_ == aud_list_page_ && aud_list_page_ >= 0 ? (aud_stage_ >= cosmetics_audio::lists::kSeriesBase ? "A  Hear it    < >  How likely    X  Take out    B  Back" : "A  Hear it    < >  How likely    X  Take out    Y  Other set    B  Back")
                   : audio_page(page_) || (page_ == cos_page_ && aud_page_ >= 0 && p.cursor == 2) ? "A  Select     B  Back"
                   : page_ == cos_select_page_ && cos_select_page_ >= 0 ? (item.choices.size() > 2 ? "A  Select     L R  Style     < >  Change     B  Back" : "A  Select     L R  Style     B  Back")
                   : cosmetics_page(page_) && select_shown(p) ? "A  Select     B  Back"
                   : cosmetics_page(page_) ? "A  Select     B  Back     C  Turn the model"
                   : env_.in_game ? (p.parent >= 0 ? "A  Select     B  Back     START  Resume" : "A  Select     B  Resume")
                                  : (p.parent >= 0 ? "A  Select     B  Back     START  Play" : "A  Select     START  Play");
  std::vector<std::string> hints;
  if (rect) {
    if (page_ == replays_page_ && replay_row(p) >= 0) hints = {"A  Open", "X  Statistics", "Y  Replay player", "B  Back"};
    else {
      std::string h = hint;
      for (size_t at; (at = h.find("     ")) != std::string::npos; h = h.substr(at + 5)) hints.push_back(h.substr(0, at));
      hints.push_back(h);
    }
  }
  const float left = x0 + (rect ? 12.0f : kBoxTextLeft), maxw = x1 - (rect ? 10.0f : kBoxTextRight) - left;
  const float hint_px = 12.0f;
  const float hint_y = rect ? y1 - 10.0f - (float)hints.size() * 15.0f : y1 - kBoxHintBottom - hint_px;
  const float top = y0 + (rect ? 12.0f : kBoxTextTop), room = hint_y - 8.0f - top;
  auto wrap = [&](float px) {
    std::vector<std::string> lines;
    std::string line, word;
    std::istringstream words(description);
    while (words >> word) {
      const std::string tryline = line.empty() ? word : line + " " + word;
      if (text_width(tryline, px) > maxw && !line.empty()) { lines.push_back(line); line = word; }
      else line = tryline;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
  };
  float px = rect ? 13.0f : 16.0f;
  std::vector<std::string> lines = wrap(px);
  auto height = [](size_t n, float s) { return n ? s + (float)(n - 1) * s * 1.3f : 0.0f; };
  while (px > (rect ? 11.0f : 12.0f) && ((!rect && lines.size() > 2) || height(lines.size(), px) > room)) { px -= 0.5f; lines = wrap(px); }
  const size_t fit = std::max<size_t>(1, (size_t)((room - px) / (px * 1.3f)) + 1);
  if (lines.size() > fit) {
    lines.resize(fit);
    std::string& last = lines.back();
    while (!last.empty() && text_width(last + "...", px) > maxw) last.pop_back();
    last += "...";
  }
  for (size_t i = 0; i < lines.size(); ++i) text(c, left, top + (float)i * px * 1.3f, px, kWhite, lines[i]);
  // Controls along the bottom edge (in a panel, one to a line).
  if (rect) {
    for (size_t i = 0; i < hints.size(); ++i) text(c, left, hint_y + (float)i * 15.0f, hint_px, Color(200, 200, 220, 200), hints[i], 0.0f, false);
  } else {
    text(c, left, hint_y, hint_px, Color(200, 200, 220, 200), hint, 0.0f, false);
  }
}

void Menu::draw(Canvas& c) const {
  if (tear_test_) { draw_tear(c); return; }
  if (page_ == lobby_page_ && lobby_) { draw_lobby(c); return; }
  if (cosmetics_ && cosmetics_->showing() && !cosmetics_page(page_)) cosmetics_->close(c);   // its models' memory back
  // (Each hands back what was loaded after it: the select in small and a skin's model are never there at once.)
  if (select_preview_ && cos_page_ >= 0) {
    const bool select = cosmetics_page(page_) && page_ != cos_edit_page_ && select_shown(*pages_[page_]);
    if (!select) select_preview_->close(c); else if (cosmetics_->showing() && !select_preview_->showing()) cosmetics_->close(c);
  }
  if (!nuc_pictures_.empty() && page_ != nuc_page_) nucleus_close(c);                        // and the Nucleus page's pictures'
  prepare_preview(c);
  const Page& p = *pages_[page_];
  if (page_ != replay_page_ || timeline_big_ < 1) draw_background(c);   // (the match covers everything)
  const float k = tr_progress();
  const bool turning = tr_from_ >= 0 && k < 1.0f;
  const Page* from = turning ? pages_[tr_from_].get() : nullptr;
  // The replay page grows out of the replay list's preview window (and goes back into it).
  // A skin's editor out of the window with its model, the same way.
  const auto grows = [&](int page) { return page >= 0 && (page == replay_page_ || page == cos_edit_page_ || page == aud_loop_page_); };
  if (turning && (grows(page_) || grows(tr_from_))) {
    const bool opening = grows(page_);
    const bool editor = (opening ? page_ : tr_from_) == cos_edit_page_;
    const Page& list = *pages_[opening ? tr_from_ : page_];
    const float open = opening ? smooth(k) : 1.0f - smooth(k);
    if (open < 0.6f) {
      c.set_transform([&] { Xform2D x; x.alpha = 1.0f - open / 0.6f; return x; }());
      draw_list(c, list, true, -1);
      c.set_transform(Xform2D());
    }
    draw_list(c, list, false, 1, open);
    // The replay page grows out of the window the match was in.
    const bool bw = browser(list);
    const float wx = bw ? kBrowserWinX : kPreviewX, wy = bw ? kBrowserWinY : kPreviewY;
    const float ww = bw ? kBrowserWinW : kPreviewW, wh = bw ? kBrowserWinH : kPreviewH;
    const float sx = ww / 640.0f, sy = wh / 480.0f;
    Xform2D grow = Xform2D::place(320, 240, wx + ww * 0.5f + (320 - wx - ww * 0.5f) * open,
                                  wy + wh * 0.5f + (240 - wy - wh * 0.5f) * open,
                                  sx + (1 - sx) * open, sy + (1 - sy) * open);
    grow.alpha = std::min(1.0f, open * 1.6f);
    c.set_transform(grow);
    if ((opening ? page_ : tr_from_) == aud_loop_page_) draw_audio_loop(c); else if (editor) draw_cosmetics_edit(c); else draw_replay(c);
    c.set_transform(Xform2D());
    return;
  }
  if (page_ == aud_loop_page_ && aud_loop_page_ >= 0) { draw_audio_loop(c); draw_audio_over(c); return; }
  if (page_ == nuc_page_ && nuc_page_ >= 0) { draw_nucleus(c); return; }
  if (page_ == replay_page_) { draw_replay(c); return; }
  if (page_ == cos_edit_page_ && cosmetics_) { draw_cosmetics_edit(c); return; }
  // Title: the game's own "Main Menu", or the page's name in its style. Changing page, the old one
  // squeezes to the left and the new one grows in from the right (9 frames).
  // The striped bar beside the title, in the row's colour; above the title, the page it is under.
  striped_tab(c, std::max(kListX + 136.0f, kListX + 18 + text_width(p.title, 26.0f)), 30, kPreviewX + kPreviewW, 56, scaled(light_now_, 0.93f));
  if (!turning && p.parent > 0) text(c, kListX + 4, 8, 13.0f, kLabel.alpha(0.75f), pages_[p.parent]->title + " >" +
                                                    (page_ == folder_page_ && !folder_at_.empty() ? " " + short_path(folder_at_) : std::string()), 0.15f);
  auto title = [&](const Page& pg) { text(c, kListX + 4, 28, 26.0f, Color(224, 224, 238), pg.title, 0.2f); };
  const float wipe = turning ? std::clamp((float)((time_ - tr_since_) / kWipe), 0.0f, 1.0f) : 1.0f;
  if (wipe < 1.0f) {
    const float w = smooth(wipe);
    Xform2D old_x = Xform2D::place(kListX + 4, 41, kListX + 4, 41, 1.0f - 0.75f * w, 1.0f - 0.4f * w);
    old_x.alpha = 1.0f - 0.6f * w;
    c.set_transform(old_x);
    title(*from);
    c.set_transform(Xform2D::place(kListX + 4, 41, kListX + 144 - 140 * w, 41, 0.25f + 0.75f * w, 1.0f));
    title(p);
    c.set_transform(Xform2D());
  } else {
    title(p);
  }
  if (!env_.version.empty()) text(c, 640 - 22 - text_width(env_.version, 11.0f), 26, 11.0f, Color(170, 170, 210, 170), env_.version, 0, false);
  if (turning) {
    // The drum: the rows of the page left and of the page entered, each along its path; the frame is
    // the old page's for the first half, the new one's after.
    const bool forward = tr_dir_ > 0;
    const Page& outer = forward ? *from : p;   // the rows going out (forward) or coming back in (back)
    const Page& inner = forward ? p : *from;
    const float e = smooth(k), out_k = forward ? e : 1.0f - e;
    draw_list(c, e < 0.5f ? *from : p, true, -1);
    if (browser(p)) draw_browser(c, p);
    else if (!p.wide) draw_preview(c, p);
    if (out_k < 0.999f) draw_list(c, outer, false, 1, out_k);
    if (out_k > 0.001f) draw_list(c, inner, false, 2, 1.0f - out_k);
    if (!browser(p)) draw_description(c, p);
    return;
  }
  if (page_ == aud_list_page_ && aud_list_page_ >= 0) draw_audio_list(c, p); else if (page_ == cos_select_page_ && cos_select_page_ >= 0) draw_select_list(c, p); else draw_list(c, p);
  if (browser(p)) {
    draw_browser(c, p);
  } else {
    if (!p.wide) draw_preview(c, p);
    draw_description(c, p);
  }
  if (confirm_open_) draw_confirm(c);
  if ((cosmetics_page(page_) || audio_page(page_)) && cosmetics_ && cosmetics_->typing()) cosmetics_->draw_typing(c, menu_paint());
  if (audio_page(page_)) draw_audio_over(c);
}

// The yes/no question: the menu dimmed behind a box in the frame's colour, No chosen first.
void Menu::draw_confirm(Canvas& c) const {
  c.rect(0, 0, 640, 480, Color(0, 0, 0, 160));
  const float w = 360, h = 150, x0 = 320 - w / 2, y0 = 240 - h / 2, x1 = x0 + w, y1 = y0 + h;
  frame_box(c, x0, y0, x1, y1, 12.0f, 3.0f, scaled(light_now_, 0.93f), Color(6, 4, 20, 235));
  text(c, x0 + 22, y0 + 18, 22.0f, kWhite, confirm_title_, 0.2f);
  text(c, x0 + 22, y0 + 54, 14.0f, Color(215, 215, 232), confirm_text_);
  for (int i = 0; i < 2; ++i) {
    const char* label = i == 0 ? "Yes" : "No";
    const bool chosen = (i == 0) == confirm_yes_;
    const float bx0 = x0 + 50 + (float)i * 150, bx1 = bx0 + 110, by0 = y1 - 52, by1 = y1 - 18;
    if (chosen) frame_box(c, bx0, by0, bx1, by1, 8.0f, 2.0f, scaled(light_now_, 0.93f).alpha(0.6f + 0.4f * flash_), Color(40, 30, 90, 220), 6.0f);
    const float px = 18.0f;
    text(c, (bx0 + bx1 - text_width(label, px)) * 0.5f, by0 + 7, px, chosen ? kWhite : Color(150, 150, 175), label, 0.1f);
  }
}


// ---------------------------------------------------------------- replays
namespace {
// Slippi's stage ids (the game's external ones): the name, a short tag for the list, and its colour.
struct StageName { int id; const char* name; const char* tag; Color color; };
constexpr StageName kStages[] = {
    {2, "Fountain of Dreams", "FoD", Color(70, 90, 200)},  {3, "Pokemon Stadium", "PS", Color(60, 150, 90)},
    {4, "Princess Peach's Castle", "PC", Color(170, 100, 140)}, {5, "Kongo Jungle", "KJ", Color(120, 90, 50)},
    {6, "Brinstar", "Br", Color(150, 60, 60)},              {7, "Corneria", "Co", Color(90, 110, 140)},
    {8, "Yoshi's Story", "YS", Color(200, 120, 160)},       {9, "Onett", "On", Color(150, 130, 70)},
    {10, "Mute City", "MC", Color(110, 110, 120)},          {11, "Rainbow Cruise", "RC", Color(150, 110, 170)},
    {12, "Jungle Japes", "JJ", Color(80, 120, 60)},         {13, "Great Bay", "GB", Color(60, 120, 150)},
    {14, "Hyrule Temple", "HT", Color(130, 120, 80)},       {15, "Brinstar Depths", "BD", Color(130, 50, 80)},
    {16, "Yoshi's Island", "YI", Color(110, 160, 90)},      {17, "Green Greens", "GG", Color(90, 170, 80)},
    {18, "Fourside", "FS", Color(70, 80, 130)},             {19, "Mushroom Kingdom", "MK", Color(150, 90, 50)},
    {20, "Mushroom Kingdom II", "MK2", Color(160, 110, 60)}, {22, "Venom", "Ve", Color(120, 100, 80)},
    {23, "Poke Floats", "PF", Color(150, 140, 190)},        {24, "Big Blue", "BB", Color(60, 100, 180)},
    {25, "Icicle Mountain", "IM", Color(130, 170, 200)},    {27, "Flat Zone", "FZ", Color(120, 130, 120)},
    {28, "Dream Land", "DL", Color(90, 160, 220)},          {29, "Yoshi's Island 64", "Y64", Color(130, 170, 110)},
    {30, "Kongo Jungle 64", "K64", Color(130, 100, 60)},    {31, "Battlefield", "BF", Color(130, 80, 180)},
    {32, "Final Destination", "FD", Color(60, 40, 110)},
};
const StageName* stage_of(int id) {
  for (const StageName& st : kStages) if (st.id == id) return &st;
  return nullptr;
}
// External character ids (the character select screen's order).
const char* const kCharacters[] = {"Captain Falcon", "Donkey Kong", "Fox", "Mr. Game & Watch", "Kirby", "Bowser", "Link", "Luigi",
                                   "Mario", "Marth", "Mewtwo", "Ness", "Peach", "Pikachu", "Ice Climbers", "Jigglypuff", "Samus",
                                   "Yoshi", "Zelda", "Sheik", "Falco", "Young Link", "Dr. Mario", "Roy", "Pichu", "Ganondorf"};
const char* const kShort[] = {"Falcon", "DK", "Fox", "G&W", "Kirby", "Bowser", "Link", "Luigi", "Mario", "Marth", "Mewtwo", "Ness",
                              "Peach", "Pikachu", "ICs", "Puff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Y. Link", "Doc",
                              "Roy", "Pichu", "Ganon"};
std::string character_name(int id, bool shortname) {
  if (id < 0 || id >= (int)(sizeof kCharacters / sizeof kCharacters[0])) return "?";
  return shortname ? kShort[id] : kCharacters[id];
}
constexpr Color kPortColor[4] = {Color(230, 60, 60), Color(70, 110, 240), Color(240, 200, 40), Color(60, 190, 80)};

// "2026-11-17T22:20:34Z" -> "Nov 17 22:20"; empty stays empty.
std::string short_date(const std::string& iso) {
  static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
  if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) < 5 || mo < 1 || mo > 12) return {};
  // The file says UTC: shown in this computer's time.
  std::tm t{};
  t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_sec = se;
#ifdef _WIN32
  const std::time_t when = _mkgmtime(&t);
  std::tm local{};
  const bool ok = when != (std::time_t)-1 && localtime_s(&local, &when) == 0;
#else
  const std::time_t when = timegm(&t);
  std::tm local{};
  const bool ok = when != (std::time_t)-1 && localtime_r(&when, &local) != nullptr;
#endif
  if (ok) t = local;
  char out[32];
  std::snprintf(out, sizeof out, "%s %d %d, %02d:%02d", months[t.tm_mon], t.tm_mday, t.tm_year + 1900, t.tm_hour, t.tm_min);
  return out;
}
// The players to show side by side: the present ones, port order (two for a 1v1).
std::vector<int> sides(const replay::Summary& s) {
  std::vector<int> v;
  for (int i = 0; i < 4; ++i) if (s.players[i].present) v.push_back(i);
  return v;
}
std::string who(const replay::PlayerSummary& p) {
  std::string n = p.name.empty() ? "P" + std::to_string(p.port + 1) : p.name;
  return n + " (" + character_name(p.character, false) + ")";
}
std::string number(double v, int decimals) {
  char b[32];
  std::snprintf(b, sizeof b, "%.*f", decimals, v);
  return b;
}
}  // namespace

// starred.txt in the replay folder: a replay's file name a line.
void Menu::load_stars() {
  if (stars_loaded_ || env_.replays.folder.empty()) return;
  stars_loaded_ = true;
  std::ifstream f(std::filesystem::u8path(env_.replays.folder) / "starred.txt", std::ios::binary);
  for (std::string line; std::getline(f, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (!line.empty()) stars_.insert(line);
  }
}
void Menu::save_stars() const {
  if (env_.replays.folder.empty()) return;
  std::error_code ec;   // the folder may not be there yet: only Slippi's replays so far
  std::filesystem::create_directories(std::filesystem::u8path(env_.replays.folder), ec);
  std::ofstream f(std::filesystem::u8path(env_.replays.folder) / "starred.txt", std::ios::binary | std::ios::trunc);
  for (const std::string& s : stars_) f << s << "\n";
}

void Menu::build_replays_page(Page& p) {
  // The folder, read as the page opens; then the filters pick and sort what the list shows.
  if (env_.replays.refresh) env_.replays.refresh();
  else all_replays_ = env_.replays.scan ? env_.replays.scan() : std::vector<replay::Summary>{};
  load_stars();
  if (!my_codes_loaded_) { my_codes_loaded_ = true; if (env_.replays.my_codes) my_codes_ = env_.replays.my_codes(); }
  if (env_.replays.refresh) take_replays(p); else apply_filters(p);
}

// The replays the reading thread has so far. A cursor left at the top stays there as newer ones come in.
void Menu::take_replays(Page& p) {
  const bool top = p.cursor == 0;
  replays_gen_ = env_.replays.generation();
  all_replays_ = env_.replays.list();
  apply_filters(p);
  if (top) p.cursor = p.scroll = 0;
}

// `path` is `folder` or somewhere inside it.
static bool within(const std::string& path, const std::string& folder) {
  if (folder.empty() || path.size() < folder.size()) return folder.empty();
  auto low = [](char c) { return c == '\\' ? '/' : (char)std::tolower((unsigned char)c); };
  for (size_t i = 0; i < folder.size(); ++i) if (low(path[i]) != low(folder[i])) return false;
  return path.size() == folder.size() || low(folder.back()) == '/' || low(path[folder.size()]) == '/';
}

// Settings > Replay folder: the drives, then the folders in one folder. A goes in, B comes out (update); a folder's
// first row chooses it. The cursor starts on the way to the replay folder, or on the folder just come out of.
void Menu::build_folder_page(Page& p) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const std::string now = full_path(env_.replays.folder);
  const std::string to = !folder_shown_.empty() && folder_shown_ != folder_at_ && within(folder_shown_, folder_at_) ? folder_shown_ : now;
  folder_shown_ = folder_at_;
  p.items.clear();
  auto use = [this](const std::string& path) {
    std::string why;
    if (env_.replays.set_folder(path, &why)) {
      env_.replays.folder = path.empty() ? env_.replays.own_folder() : path;
      if (stars_loaded_) {   // the stars go along: they are kept in the replay folder
        stars_loaded_ = false;
        load_stars();
        if (!stars_.empty()) save_stars();
      }
      return leave();
    }
    folder_note_ = why;
    if (env_.sound) env_.sound(kSoundError);
    return Outcome::None;
  };
  auto go = [this](const std::string& to) { return [this, to] { folder_at_ = to; folder_note_.clear(); return Outcome::None; }; };
  const fs::path at = fs::u8path(folder_at_);
  std::vector<std::pair<std::string, std::string>> inside;   // name, path
  int replays = 0;
  if (folder_at_.empty()) {
    if (env_.replays.drives) for (const std::string& d : env_.replays.drives()) inside.emplace_back(d, d);
  } else {
    for (fs::directory_iterator it(at, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code e;
      const std::string name = it->path().filename().u8string();
      if (it->is_directory(e)) {
        if (!name.empty() && name[0] != '$' && name[0] != '.' && name != "System Volume Information") inside.emplace_back(name, it->path().u8string());
      } else if (name.size() > 4 && (name.compare(name.size() - 4, 4, ".slp") == 0 || name.compare(name.size() - 4, 4, ".SLP") == 0)) {
        ++replays;
      }
    }
    std::sort(inside.begin(), inside.end(), [](const auto& a, const auto& b) {
      return std::lexicographical_compare(a.first.begin(), a.first.end(), b.first.begin(), b.first.end(),
                                          [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); });
    });
    Item i;
    i.kind = Item::Action;
    i.label = "Use this folder";
    if (replays) i.value = [replays] { return std::to_string(replays) + (replays == 1 ? " replay" : " replays"); };
    i.describe = [this, same = within(now, folder_at_) && within(folder_at_, now)] {
      if (!folder_note_.empty()) return folder_note_;
      return std::string(same ? "This is your replay folder now." : "Your next matches are recorded here, and Browse shows the replays here. "
                                                                    "Replays in the folder used until now stay there.");
    };
    i.act = [use, path = folder_at_] { return use(path); };
    p.items.push_back(i);
  }
  int cursor = 0;
  for (const auto& [name, path] : inside) {
    Item i;
    i.kind = Item::Action;
    i.label = name;
    while (i.label.size() > 48) { do i.label.pop_back(); while (!i.label.empty() && ((unsigned char)i.label.back() & 0xC0) == 0x80); }
    if (i.label.size() < name.size()) i.label += "...";
    i.description = within(now, path) ? "Your replay folder is " + std::string(within(path, now) ? "this one" : "in here") + ": " + short_path(now) + "."
                                      : "Opens " + short_path(path) + ".";
    i.act = go(path);
    if (within(to, path)) cursor = (int)p.items.size();
    p.items.push_back(i);
  }
  if (folder_at_.empty() && env_.replays.own_folder && full_path(env_.replays.own_folder()) != now) {
    Item i;
    i.kind = Item::Action;
    i.label = "Use the game's own folder";
    i.description = "Back to " + short_path(full_path(env_.replays.own_folder())) + ", where the replays go when no folder is chosen.";
    i.act = [use] { return use(std::string()); };
    p.items.push_back(i);
  }
  p.cursor = cursor;
  p.scroll = std::clamp(cursor - kMaxRows / 2, 0, std::max(0, (int)p.items.size() - kMaxRows));
}

void Menu::apply_filters(Page& p) {
  // The replay under the cursor stays under it when it is still shown.
  const int was = replay_row(p);
  const std::string keep_path = was >= 0 ? replays_[(size_t)was].path : std::string();
  const int keep = p.cursor;
  p.items.clear();
  replays_.clear();
  for (const replay::Summary& r : all_replays_) if (filter_match(r, filter_)) replays_.push_back(r);
  auto length = [](const replay::Summary& r) { return r.last_frame; };
  if (filter_.sort == 1) std::reverse(replays_.begin(), replays_.end());
  if (filter_.sort == 2) std::stable_sort(replays_.begin(), replays_.end(), [&](const auto& a, const auto& b) { return length(a) > length(b); });
  if (filter_.sort == 3) std::stable_sort(replays_.begin(), replays_.end(), [&](const auto& a, const auto& b) { return length(a) < length(b); });
  for (size_t k = 0; k < replays_.size(); ++k) {
    const replay::Summary& r = replays_[k];
    Item i;
    i.kind = Item::Action;
    const StageName* st = stage_of(r.stage);
    i.chip = st ? st->tag : "?";
    i.chip_color = st ? st->color : Color(90, 90, 100);
    const std::vector<int> v = sides(r);
    auto side = [&](size_t a, size_t b) {
      std::string t;
      for (size_t j = a; j < b && j < v.size(); ++j) t += (t.empty() ? "" : "/") + character_name(r.players[v[j]].character, true);
      return t;
    };
    const size_t half = v.size() > 2 ? v.size() / 2 : 1;
    i.left = side(0, half);
    i.right = side(half, v.size());
    if (i.left.empty()) i.left = "?";
    if (i.right.empty()) i.right = "?";
    for (size_t j = 0; j < v.size(); ++j) if (v[j] == r.winner) i.crown = j < half ? 0 : 1;
    i.label = i.left + " vs " + i.right;
    i.value = [len = replay::clock(r.last_frame - replay::kFirstFrame)] { return len; };
    // The facts: where, when, how long, who won, the clips.
    std::string facts = std::string(st ? st->name : "Stage " + std::to_string(r.stage));
    const std::string date = short_date(r.start_at);
    if (!date.empty()) facts += ", " + date;
    facts += ", " + replay::clock(r.last_frame - replay::kFirstFrame) + ". ";
    if (r.winner >= 0) {
      const replay::PlayerSummary& w = r.players[r.winner];
      facts += who(w) + " won";
      if (w.end_stocks > 0) facts += " with " + std::to_string(w.end_stocks) + (w.end_stocks == 1 ? " stock" : " stocks");
      std::string others;
      for (int j : v) if (j != r.winner) others += (others.empty() ? "" : " and ") + who(r.players[j]);
      if (!others.empty()) facts += " against " + others;
      facts += ".";
    } else {
      std::string all;
      for (int j : v) all += (all.empty() ? "" : " vs ") + who(r.players[j]);
      facts += all + (r.end_method == 7 ? ", left with L+R+A+Start." : r.finished ? ", no winner." : ", not finished.");
    }
    if (r.phillip_ports) {
      std::string who;
      for (int k = 0; k < 4; ++k) if (r.phillip_ports & (1 << k)) who += (who.empty() ? "P" : " and P") + std::to_string(k + 1);
      facts += " Phillip played " + who + ".";
    }
    if (!r.clips.empty()) facts += " " + std::to_string(r.clips.size()) + (r.clips.size() == 1 ? " clip mark." : " clip marks.");
    if (r.clip_start != replay::kFirstFrame) facts += " A saved clip.";
    if (env_.replays.play_logged) facts += " Y plays it in the logging player.";
    i.description = facts;
    i.link = replay_page_;   // the arrow: A opens its page
    i.replay = (int)k;
    i.act = [this, k] { open_replay(k); return Outcome::None; };
    p.items.push_back(i);
  }
  if (replays_.empty() && !all_replays_.empty()) {
    Item i;
    i.kind = Item::Action;
    i.label = "No replays match the filters";
    i.description = "Z moves to the filters; Reset filters shows every replay again.";
    p.items.push_back(i);
  } else if (replays_.empty()) {
    Item i;
    i.kind = Item::Action;
    const bool reading = env_.replays.reading && env_.replays.reading(nullptr, nullptr);
    i.label = reading ? "Reading your replays..." : "No replays yet";
    i.description = "Every match you play is recorded" + (env_.replays.folder.empty() ? std::string(".") : " in " + short_path(full_path(env_.replays.folder)) + ".") +
                    " They show here.";
    p.items.push_back(i);
  }
  p.cursor = std::clamp(keep, 0, (int)p.items.size() - 1);
  for (size_t k = 0; k < replays_.size() && !keep_path.empty(); ++k)
    if (replays_[k].path == keep_path) { p.cursor = (int)k; break; }
  const int most = browser(p) ? kBrowserRows : kMaxRows;
  p.scroll = std::clamp(p.scroll, std::max(0, p.cursor - most + 1), std::min(p.cursor, std::max(0, (int)p.items.size() - most)));
}

// The replay under the replay list's cursor (its index in replays_), -1 on a setting.
int Menu::replay_row(const Page& p) const {
  if (p.cursor < 0 || (size_t)p.cursor >= p.items.size() || p.items[(size_t)p.cursor].link != replay_page_) return -1;
  int k = 0;
  for (int i = 0; i < p.cursor; ++i) k += p.items[(size_t)i].link == replay_page_;
  return k < (int)replays_.size() ? k : -1;
}

// ---------------------------------------------------------------- the replay browser
void Menu::load_stock_icons(Canvas& canvas) {
  // IfAll's Stc_scemdls: its material animations' second node (the first icon) carries the texture
  // animation whose frame k is gm_80168B34's index k (MatchHud draws them the same way).
  std::vector<uint8_t> file;
  Archive a;
  if (!env_.disc_file || !(env_.disc_file("IfAll.usd", file) || env_.disc_file("IfAll.dat", file)) || !a.load(std::move(file))) return;
  uint32_t list = 0, desc = 0, mats = 0, root = 0, node = 0, ma = 0, ta = 0;
  if (!a.root("Stc_scemdls", &list) || !a.pointer(list, &desc) || !a.pointer(desc + 8, &mats) || !a.pointer(mats, &root) ||
      !a.pointer(root, &node) || !a.pointer(node + 8, &ma) || !a.pointer(ma + 8, &ta))
    return;
  // Frame k's image and palette come from the texture animation's tracks (TIMG 1, TCLT 10), as
  // HsdModel::apply_texanim reads them; each pair is uploaded once.
  auto f32at = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float f; std::memcpy(&f, &w, 4); return std::isfinite(f) ? f : 0.0f; };
  uint32_t aobj = 0, fobj0 = 0, images = 0, tluts = 0;
  uint16_t n_img = 0, n_tlut = 0;
  if (!a.pointer(ta + 8, &aobj) || !a.pointer(aobj + 8, &fobj0) || !a.pointer(ta + 0x0C, &images) || !a.u16(ta + 0x14, &n_img) || !n_img) return;
  const bool has_tluts = a.pointer(ta + 0x10, &tluts) && a.u16(ta + 0x16, &n_tlut) && n_tlut;
  auto track = [&](int type, float at, float* out) {
    uint32_t fobj = fobj0;
    for (int guard = 0; guard < 32; ++guard) {
      uint32_t length = 0, data = 0;
      a.u32(fobj + 4, &length);
      const uint8_t* h = a.bytes(fobj + 0x0C, 3);
      if (h && h[0] == type && a.pointer(fobj + 0x10, &data))
        if (const uint8_t* b = a.bytes(data, length)) { *out = evaluate_track(b, length, (int16_t)f32at(fobj + 8), h[1], h[2], at); return true; }
      if (!a.pointer(fobj, &fobj)) break;
    }
    return false;
  };
  const int frames = std::clamp((int)f32at(aobj + 4), 0, 400);
  std::map<std::pair<int, int>, Texture> made;
  for (int k = 0; k <= frames; ++k) {
    float vi = 0, vt = 0;
    if (!track(1, (float)k, &vi)) { stock_icons_.push_back(Texture()); continue; }
    const int img = std::clamp((int)vi, 0, n_img - 1);
    const int tl = has_tluts && track(10, (float)k, &vt) ? std::clamp((int)vt, 0, n_tlut - 1) : (has_tluts ? std::min(img, n_tlut - 1) : -1);
    auto found = made.find({img, tl});
    if (found != made.end()) { stock_icons_.push_back(found->second); continue; }
    Texture t;
    uint32_t desc = 0, data = 0, format = 0;
    uint16_t w = 0, h = 0;
    if (a.pointer(images + 4 * (uint32_t)img, &desc) && a.pointer(desc, &data) && a.u16(desc + 4, &w) && a.u16(desc + 6, &h) &&
        a.u32(desc + 8, &format) && w && h && w <= 256 && h <= 256 && format <= 14) {
      const uint32_t bytes = gx::texture_level_bytes(w, h, format);
      const uint8_t* texels = a.bytes(data, bytes);
      const uint8_t* palette = nullptr;
      uint32_t pal = 0, pal_format = 0, tdesc = 0;
      uint16_t entries = 0;
      if (tl >= 0 && a.pointer(tluts + 4 * (uint32_t)tl, &tdesc) && a.pointer(tdesc, &pal) && a.u32(tdesc + 4, &pal_format) && a.u16(tdesc + 0x0C, &entries))
        palette = a.bytes(pal, entries * 2u);
      const bool needs_palette = format == 8 || format == 9 || format == 10;
      if (texels && (!needs_palette || palette))
        t = canvas.upload(texels, bytes, (int)w, (int)h, (uint8_t)format, needs_palette ? palette : nullptr, needs_palette ? (int)entries : 0, (uint8_t)pal_format);
    }
    made[{img, tl}] = t;
    stock_icons_.push_back(t);
  }
}

Texture Menu::stock_texture(int character, int costume) const {
  const int k = character < 0 ? 26 : stock_icon_index(character, character == 0x13 ? 7 : -1, costume);
  return k >= 0 && k < (int)stock_icons_.size() ? stock_icons_[(size_t)k] : Texture();
}

void Menu::stock_icon(Canvas& c, int character, int costume, float x, float y, float s, float alpha) const {
  const int k = stock_icon_index(character, character == 0x13 ? 7 : -1, costume);
  if (k >= 0 && k < (int)stock_icons_.size() && stock_icons_[(size_t)k]) {
    c.image(stock_icons_[(size_t)k], x, y, x + s, y + s, 0, 0, 1, 1, kWhite.alpha(alpha), Blend::Modulate);
  } else {
    disc(c, x + s * 0.5f, y + s * 0.5f, s * 0.35f, Color(200, 200, 220).alpha(alpha));   // no icons on this disc
  }
}

// A replay's row in the browser: the stage's tag, the players with their stock icons (the ones lost
// dimmed) and a crown before the winner, then the date (the length is the row's value).
void Menu::draw_browser_row(Canvas& c, const Item& it, bool sel, float x, float date_right, float cy, float px) const {
  if (it.replay < 0 || (size_t)it.replay >= replays_.size()) return;
  const replay::Summary& r = replays_[(size_t)it.replay];
  // A star before a starred replay.
  if (stars_.count(replay_key(r.path))) star(c, x - 8.5f, cy, px * 0.42f, sel ? Color(110, 60, 0) : Color(255, 214, 90));
  // The stage.
  const float cpx = px * 0.62f, cw = std::max(30.0f, text_width(it.chip, cpx) + 8);
  fill(c, rounded(x, cy - px * 0.5f + 1, x + cw, cy + px * 0.5f - 1, 3.0f, 3), it.chip_color.alpha(sel ? 1.0f : 0.8f), it.chip_color.alpha(sel ? 1.0f : 0.8f), 0, 1);
  text(c, x + (cw - text_width(it.chip, cpx)) * 0.5f, cy - cpx * 0.5f, cpx, kWhite, it.chip, 0.0f, false);
  x += cw + 10;
  // The date, without the year: "Dec 16, 21:04".
  std::string date = short_date(r.start_at);
  if (const size_t comma = date.find(','); comma != std::string::npos) {
    const size_t space = date.rfind(' ', comma);
    if (space != std::string::npos) date.erase(space, comma - space);
  }
  const float dpx = px * 0.9f;
  if (!date.empty()) text(c, date_right - text_width(date, dpx), cy - dpx * 0.5f, dpx, sel ? Color(60, 38, 0) : kLabel.alpha(0.8f), date, 0.1f, !sel);
  const float room = date_right - (date.empty() ? 0.0f : text_width(date, dpx)) - 16.0f - x;
  // The players: each one stock icon (the fighter in its costume) and the name, with a crown before
  // the winner; when that is too wide (team games), the icons alone.
  const std::vector<int> v = sides(r);
  const size_t half = v.size() > 2 ? v.size() / 2 : 1;
  const float npx = px * 0.9f, s = std::round(px * 1.2f), vs_w = text_width(" vs ", npx * 0.8f), slash_w = text_width(" / ", npx * 0.8f);
  auto width = [&](bool names) {
    float w = 0;
    for (size_t j = 0; j < v.size(); ++j) {
      const replay::PlayerSummary& pl = r.players[v[(size_t)j]];
      if (j) w += j == half ? vs_w : slash_w;
      if (v[j] == r.winner) w += 13;
      w += s + 3;
      if (names) w += text_width(character_name(pl.character, true), npx);
    }
    return w;
  };
  const bool names = width(true) <= room;
  const Color name_dark(20, 12, 0);
  for (size_t j = 0; j < v.size(); ++j) {
    const replay::PlayerSummary& pl = r.players[v[(size_t)j]];
    if (j) {
      const char* sep = j == half ? " vs " : " / ";
      text(c, x, cy - npx * 0.4f, npx * 0.8f, sel ? Color(80, 50, 0) : kLabel.alpha(0.6f), sep, 0.1f, !sel);
      x += j == half ? vs_w : slash_w;
    }
    if (v[j] == r.winner) {
      // A crown: three points over a band.
      const Color gc = sel ? Color(120, 70, 0) : Color(255, 200, 40);
      const float base = cy + npx * 0.12f, top = cy - npx * 0.4f, band = cy + npx * 0.3f;
      c.rect(x, base, x + 10, band, gc);
      for (int q = 0; q < 3; ++q) {
        const float p0 = x + q * 4.0f - (q == 2 ? 2.0f : 0.0f);
        const Vertex2D t4[4] = {{p0, base, 0, 0, gc}, {p0 + 1.0f, top + (q == 1 ? 0.0f : 2.0f), 0, 0, gc},
                                {p0 + 3.0f, top + (q == 1 ? 0.0f : 2.0f), 0, 0, gc}, {p0 + 4.0f, base, 0, 0, gc}};
        c.quad(t4, nullptr, Blend::Solid);
      }
      x += 13;
    }
    stock_icon(c, pl.character, pl.color, x, cy - s * 0.5f, s, 1.0f);
    x += s + 3;
    if (names) {
      const std::string name = character_name(pl.character, true);
      text(c, x, cy - npx * 0.5f, npx, sel ? name_dark : mix(kPortColor[pl.port & 3], kWhite, 0.55f), name, 0.15f, !sel);
      x += text_width(name, npx);
    }
  }
}

// The browser around the list: the filters on the left, the match on the right, the controls on the
// title's bar.
void Menu::draw_browser(Canvas& c, const Page& p) const {
  draw_preview(c, p);
  draw_filters(c);
  const char* hint = drop_open_ ? "A  Choose     B  Close     L/R held  Faster"
                     : filter_focus_ ? "A  Values     Left/Right  Change     Z  List"
                                     : "A  Open     X  Statistics     Y  Star     Z  Filters";
  text(c, kBrowserWinX + kBrowserWinW - text_width(hint, 11.0f), 37, 11.0f, Color(235, 235, 250, 230), hint, 0.0f, false);
  draw_dropdown(c);
}

// ---------------------------------------------------------------- the browser's filters
namespace {
std::string player_key(const replay::PlayerSummary& p) { return !p.code.empty() ? p.code : p.name; }
}  // namespace

bool Menu::filter_match(const replay::Summary& r, const ReplayFilter& f) const {
  const std::vector<int> v = sides(r);
  auto has = [&](int ch) { for (int i : v) if (r.players[i].character == ch) return true; return false; };
  if (f.character >= 0 && f.against >= 0) {
    // A matchup: one player as Character and another, on the other side, as Against.
    bool ok = false;
    for (int i : v)
      for (int j : v)
        if (i != j && r.players[i].character == f.character && r.players[j].character == f.against &&
            (!r.teams || r.players[i].team != r.players[j].team))
          ok = true;
    if (!ok) return false;
  } else if (f.character >= 0 && !has(f.character)) {
    return false;
  } else if (f.against >= 0 && !has(f.against)) {
    return false;
  }
  if (f.stage >= 0 && r.stage != f.stage) return false;
  if (!f.player.empty()) {
    bool ok = false;
    for (int i : v) if (player_key(r.players[i]) == f.player) ok = true;
    if (!ok) return false;
  }
  if (f.result) {
    int me = -1;
    for (int i : v)
      for (const std::string& code : my_codes_)
        if (!code.empty() && r.players[i].code == code) me = i;
    if (me < 0 || r.winner < 0) return false;
    const bool won = r.winner == me || (r.teams && r.players[r.winner].team == r.players[me].team);
    if (won != (f.result == 1)) return false;
  }
  if (f.type) {
    bool online = false, cpu = false;
    for (int i : v) { online = online || !r.players[i].code.empty(); cpu = cpu || r.players[i].type == 1; }
    if (f.type == 1 && !online) return false;
    if (f.type == 2 && online) return false;
    if (f.type == 3 && !cpu) return false;
    if (f.type == 4 && !r.phillip_ports) return false;
  }
  if (f.starred && !stars_.count(replay_key(r.path))) return false;
  return true;
}

// A filter's values: Any first, then what the replays have, each with how many replays it would
// show with the other filters as they are (none that would show nothing, but the one chosen).
std::vector<Menu::FilterOption> Menu::filter_options(int field) const {
  std::vector<FilterOption> out;
  auto count = [&](auto&& set) {
    ReplayFilter f = filter_;
    set(f);
    int n = 0;
    for (const replay::Summary& r : all_replays_) n += filter_match(r, f) ? 1 : 0;
    return n;
  };
  auto add = [&](int value, std::string label, int n) { FilterOption o; o.value = value; o.label = std::move(label); o.count = n; out.push_back(o); };
  auto by_count = [&](size_t from) {
    if (from >= out.size()) return;   // nothing after `from` to sort
    std::stable_sort(out.begin() + (long)from, out.end(), [](const FilterOption& a, const FilterOption& b) { return a.count > b.count; });
  };
  switch (field) {
    case 0:
    case 1: {
      add(-1, "Any", count([&](ReplayFilter& f) { (field ? f.against : f.character) = -1; }));
      for (int ch = 0; ch < 26; ++ch) {
        const int n = count([&](ReplayFilter& f) { (field ? f.against : f.character) = ch; });
        if (n || (field ? filter_.against : filter_.character) == ch) {
          add(ch, character_name(ch, false), n);
          out.back().icon = ch;
        }
      }
      by_count(1);
      break;
    }
    case 2: {
      add(-1, "Any", count([&](ReplayFilter& f) { f.stage = -1; }));
      std::set<int> ids;
      for (const replay::Summary& r : all_replays_) ids.insert(r.stage);
      for (int id : ids) {
        const int n = count([&](ReplayFilter& f) { f.stage = id; });
        const StageName* st = stage_of(id);
        if (n || filter_.stage == id) add(id, st ? st->name : "Stage " + std::to_string(id), n);
      }
      by_count(1);
      break;
    }
    case 3: {
      add(-1, "Anyone", count([&](ReplayFilter& f) { f.player.clear(); }));
      // This player's own codes first, then a line, then everyone else in the replays.
      std::map<std::string, std::string> names;   // key -> the name last seen with it
      for (auto it = all_replays_.rbegin(); it != all_replays_.rend(); ++it)
        for (int i : sides(*it)) {
          const replay::PlayerSummary& pl = it->players[i];
          if (!player_key(pl).empty()) names[player_key(pl)] = pl.name;
        }
      auto label = [&](const std::string& key) {
        const auto n = names.find(key);
        const std::string name = n != names.end() ? n->second : std::string();
        return name.empty() || name == key ? key : name + "  " + key;
      };
      auto option = [&](const std::string& key) {
        FilterOption o;
        o.key = key;
        o.label = label(key);
        o.count = count([&](ReplayFilter& f) { f.player = key; });
        return o;
      };
      for (const std::string& code : my_codes_) if (!code.empty()) out.push_back(option(code));
      const size_t mine = out.size();
      for (const auto& [key, name] : names) {
        if (std::find(my_codes_.begin(), my_codes_.end(), key) != my_codes_.end()) continue;
        FilterOption o = option(key);
        if (o.count || filter_.player == key) out.push_back(o);
      }
      const bool line_added = mine > 1 && out.size() > mine;
      if (line_added) { FilterOption line; line.divider = true; out.insert(out.begin() + (long)mine, line); }
      by_count(line_added ? mine + 1 : mine);   // no other players: no line, and nothing to sort
      break;
    }
    case 4: {
      const char* names[] = {"Any", "Won", "Lost"};
      for (int k = 0; k < 3; ++k) add(k, names[k], count([&](ReplayFilter& f) { f.result = k; }));
      break;
    }
    case 5: {
      const char* names[] = {"All", "Online", "Offline", "Against a CPU", "With Phillip"};
      for (int k = 0; k < 5; ++k) add(k, names[k], count([&](ReplayFilter& f) { f.type = k; }));
      break;
    }
    case 6:
      add(0, "Any", count([&](ReplayFilter& f) { f.starred = false; }));
      add(1, "Starred only", count([&](ReplayFilter& f) { f.starred = true; }));
      break;
    case 7: {
      const char* names[] = {"Newest", "Oldest", "Longest", "Shortest"};
      for (int k = 0; k < 4; ++k) add(k, names[k], -1);
      break;
    }
    default: break;
  }
  return out;
}

int Menu::filter_current(int field, const std::vector<FilterOption>& options) const {
  for (size_t i = 0; i < options.size(); ++i) {
    const FilterOption& o = options[i];
    if (o.divider) continue;
    const bool on = field == 0 ? o.value == filter_.character : field == 1 ? o.value == filter_.against
                  : field == 2 ? o.value == filter_.stage : field == 3 ? (o.key.empty() ? filter_.player.empty() : o.key == filter_.player)
                  : field == 4 ? o.value == filter_.result : field == 5 ? o.value == filter_.type
                  : field == 6 ? o.value == (filter_.starred ? 1 : 0) : field == 7 ? o.value == filter_.sort : false;
    if (on) return (int)i;
  }
  return 0;
}

void Menu::filter_set(int field, const FilterOption& o) {
  switch (field) {
    case 0: filter_.character = o.value; break;
    case 1: filter_.against = o.value; break;
    case 2: filter_.stage = o.value; break;
    case 3: filter_.player = o.key; break;
    case 4: filter_.result = o.value; break;
    case 5: filter_.type = o.value; break;
    case 6: filter_.starred = o.value == 1; break;
    case 7: filter_.sort = o.value; break;
    default: break;
  }
}

void Menu::toggle_star(size_t k) {
  if (k >= replays_.size()) return;
  const std::string key = replay_key(replays_[k].path);
  if (!stars_.erase(key)) stars_.insert(key);
  if (env_.sound) env_.sound(kSoundSelect);
  save_stars();
  if (filter_.starred) apply_filters(*pages_[replays_page_]);
}

Outcome Menu::update_filters(const Buttons& in) {
  auto snd = [&](int s) { if (env_.sound) env_.sound(s); };
  Page& list = *pages_[replays_page_];
  if (drop_open_) {
    const int n = (int)drop_.size();
    auto step = [&](int d) {
      for (int g = 0; g < n; ++g) { drop_cursor_ = (drop_cursor_ + d + n) % n; if (!drop_[(size_t)drop_cursor_].divider) break; }
    };
    if (in.up && n) { step(-1); snd(kSoundMove); }
    if (in.down && n) { step(1); snd(kSoundMove); }
    if (drop_cursor_ < drop_scroll_) drop_scroll_ = drop_cursor_;
    if (drop_cursor_ >= drop_scroll_ + kDropRows) drop_scroll_ = drop_cursor_ - kDropRows + 1;
    if (in.a && n) {
      filter_set(filter_cursor_, drop_[(size_t)drop_cursor_]);
      drop_open_ = false;
      snd(kSoundSelect);
      apply_filters(list);
    } else if (in.b) {
      drop_open_ = false;
      snd(kSoundBack);
    }
    return Outcome::None;
  }
  if (in.b) { filter_focus_ = false; snd(kSoundBack); return Outcome::None; }
  if (in.up) { filter_cursor_ = (filter_cursor_ + kFilterRows - 1) % kFilterRows; snd(kSoundMove); }
  if (in.down) { filter_cursor_ = (filter_cursor_ + 1) % kFilterRows; snd(kSoundMove); }
  const bool reset = filter_cursor_ == kFilterRows - 1;
  if ((in.left || in.right) && !reset) {
    const std::vector<FilterOption> opts = filter_options(filter_cursor_);
    int at = filter_current(filter_cursor_, opts);
    const int d = in.right ? 1 : -1;
    int next = at;
    for (int g = 0; g < (int)opts.size(); ++g) {
      next += d;
      if (next < 0 || next >= (int)opts.size()) { next = at; break; }
      if (!opts[(size_t)next].divider) break;
    }
    if (next != at) { filter_set(filter_cursor_, opts[(size_t)next]); apply_filters(list); snd(kSoundMove); }
    else snd(kSoundError);
  }
  if (in.a) {
    if (reset) {
      filter_ = ReplayFilter();
      apply_filters(list);
      snd(kSoundSelect);
    } else {
      drop_ = filter_options(filter_cursor_);
      drop_cursor_ = filter_current(filter_cursor_, drop_);
      drop_scroll_ = std::clamp(drop_cursor_ - kDropRows / 2, 0, std::max(0, (int)drop_.size() - kDropRows));
      drop_open_ = !drop_.empty();
      snd(kSoundSelect);
    }
  }
  return Outcome::None;
}

// A filter's value as the panel shows it (no counting: the panel is drawn every frame).
std::string Menu::filter_value(int field, int* icon) const {
  *icon = -1;
  switch (field) {
    case 0: case 1: { const int ch = field ? filter_.against : filter_.character; if (ch < 0) return "Any"; *icon = ch; return character_name(ch, false); }
    case 2: { if (filter_.stage < 0) return "Any"; const StageName* st = stage_of(filter_.stage); return st ? st->name : "Stage " + std::to_string(filter_.stage); }
    case 3: {
      if (filter_.player.empty()) return "Anyone";
      for (const replay::Summary& r : all_replays_)
        for (int i : sides(r))
          if (player_key(r.players[i]) == filter_.player && !r.players[i].name.empty() && r.players[i].name != filter_.player)
            return r.players[i].name + "  " + filter_.player;
      return filter_.player;
    }
    case 4: { const char* n[] = {"Any", "Won", "Lost"}; return n[std::clamp(filter_.result, 0, 2)]; }
    case 5: { const char* n[] = {"All", "Online", "Offline", "Against a CPU", "With Phillip"}; return n[std::clamp(filter_.type, 0, 4)]; }
    case 6: return filter_.starred ? "Starred only" : "Any";
    case 7: { const char* n[] = {"Newest", "Oldest", "Longest", "Shortest"}; return n[std::clamp(filter_.sort, 0, 3)]; }
    default: return {};
  }
}

// The filter panel: each filter's name and what it is set to; the cursor's row gold while the panel
// has it.
void Menu::draw_filters(Canvas& c) const {
  const float x0 = kFilterX0, y0 = kBrowserWinY, x1 = kFilterX1, y1 = kBrowserWinY + kBrowserWinH;
  const Color edge = filter_focus_ ? scaled(light_now_, 0.93f) : kBox;
  frame_box(c, x0, y0, x1, y1, 12.0f, 3.0f, edge, Color(6, 4, 20, 210), filter_focus_ ? 8.0f : 0.0f);
  text(c, x0 + 12, y0 + 7, 15.0f, Color(224, 224, 238), "Filters", 0.15f);
  std::string shown = std::to_string(replays_.size()) + " of " + std::to_string(all_replays_.size());
  if (size_t done = 0, total = 0; env_.replays.reading && env_.replays.reading(&done, &total)) shown = total ? "Reading " + std::to_string(done) + "/" + std::to_string(total) : std::string("Reading...");
  text(c, x1 - 12 - text_width(shown, 12.0f), y0 + 9, 12.0f, kValue, shown, 0.1f);
  const float top = y0 + 29, rh = (y1 - 7 - top) / (float)kFilterRows, px = 12.5f;
  for (int i = 0; i < kFilterRows; ++i) {
    const float y = top + rh * (float)i, cy = y + rh * 0.5f;
    const bool sel = filter_focus_ && i == filter_cursor_;
    if (sel) {
      fill(c, rounded(x0 + 6, y + 1, x1 - 6, y + rh - 1, 5.0f), Color(255, 226, 122), Color(224, 164, 0), y + 1, y + rh - 1);
    } else if (i == filter_cursor_) {
      band(c, rounded(x0 + 7, y + 2, x1 - 7, y + rh - 2, 5.0f), rounded(x0 + 6, y + 1, x1 - 6, y + rh - 1, 5.0f), Color(255, 214, 90, 90), Color(255, 214, 90, 90));
    }
    const bool reset = i == kFilterRows - 1;
    const Color lc = sel ? Color(20, 12, 0) : reset ? kLabel.alpha(0.8f) : kLabel;
    text(c, x0 + 14, cy - px * 0.5f, px, lc, kFilterNames[i], 0.12f, !sel);
    if (reset) continue;
    int icon = -1;
    std::string value = filter_value(i, &icon);
    const ReplayFilter none;
    const bool set = i == 0 ? filter_.character != none.character : i == 1 ? filter_.against != none.against : i == 2 ? filter_.stage != none.stage
                   : i == 3 ? !filter_.player.empty() : i == 4 ? filter_.result != 0 : i == 5 ? filter_.type != 0 : i == 6 ? filter_.starred : filter_.sort != 0;
    const float vpx = 12.0f, room = x1 - x0 - 100 - (icon >= 0 ? 18 : 0);
    while (value.size() > 3 && text_width(value, vpx) > room) value = value.substr(0, value.size() - 4) + "...";
    const float vw = text_width(value, vpx);
    const Color vc = sel ? Color(40, 24, 0) : set ? kValue : kLabel.alpha(0.55f);
    text(c, x1 - 14 - vw, cy - vpx * 0.5f, vpx, vc, value, 0.1f, !sel);
    if (icon >= 0) stock_icon(c, icon, 0, x1 - 14 - vw - 17, cy - 7.5f, 15.0f, 1.0f);
  }
}

// A filter's values, open under its row: Any, then each with its count; the cursor's gold.
void Menu::draw_dropdown(Canvas& c) const {
  if (!drop_open_ || drop_.empty()) return;
  const float top_rows = kBrowserWinY + 29, rh_f = (kBrowserWinY + kBrowserWinH - 7 - top_rows) / (float)kFilterRows;
  const float row_y = top_rows + rh_f * (float)filter_cursor_;
  const int shown = std::min((int)drop_.size(), kDropRows);
  const float rh = 19.0f, w = 250.0f, h = rh * (float)shown + 12.0f;
  const float x0 = kFilterX0 + 70, x1 = x0 + w;
  float y0 = row_y + rh_f + 2;
  if (y0 + h > 474) y0 = std::max(8.0f, row_y - h - 2);
  frame_box(c, x0, y0, x1, y0 + h, 10.0f, 3.0f, scaled(light_now_, 0.93f), Color(10, 8, 32, 245), 8.0f);
  for (int i = 0; i < shown; ++i) {
    const int k = drop_scroll_ + i;
    const FilterOption& o = drop_[(size_t)k];
    const float y = y0 + 6 + rh * (float)i, cy = y + rh * 0.5f;
    if (o.divider) { c.rect(x0 + 12, cy - 0.75f, x1 - 12, cy + 0.75f, kLabel.alpha(0.5f)); continue; }
    const bool sel = k == drop_cursor_;
    if (sel) fill(c, rounded(x0 + 5, y + 1, x1 - 5, y + rh - 1, 5.0f), Color(255, 226, 122), Color(224, 164, 0), y + 1, y + rh - 1);
    float x = x0 + 12;
    if (o.icon >= 0) { stock_icon(c, o.icon, 0, x, cy - 7.5f, 15.0f, 1.0f); x += 19; }
    const float px = 12.5f;
    std::string label = o.label;
    const std::string n = o.count >= 0 ? std::to_string(o.count) : std::string();
    const float room = x1 - 14 - (n.empty() ? 0.0f : text_width(n, 11.0f) + 10) - x;
    while (label.size() > 3 && text_width(label, px) > room) label = label.substr(0, label.size() - 4) + "...";
    text(c, x, cy - px * 0.5f, px, sel ? Color(20, 12, 0) : kLabel, label, 0.1f, !sel);
    if (!n.empty()) text(c, x1 - 14 - text_width(n, 11.0f), cy - 5.5f, 11.0f, sel ? Color(60, 38, 0) : kValue.alpha(0.85f), n, 0.0f, !sel);
  }
  if ((int)drop_.size() > shown) {
    // How far down the list is.
    const float t = y0 + 6, len = rh * (float)shown, bx = x1 - 6;
    c.rect(bx, t, bx + 2, t + len, Color(255, 255, 255, 30));
    c.rect(bx, t + len * (float)drop_scroll_ / (float)drop_.size(), bx + 2, t + len * (float)(drop_scroll_ + shown) / (float)drop_.size(), kValue);
  }
}

// The replay list's preview window: the highlighted replay's match, once the cursor rests on it
// (its stage, fighters and camera load then, in the replay page's memory).
void Menu::draw_list_match(Canvas& c, const Page& p, float x0, float y0, float x1, float y1) const {
  const int k = replay_row(p);
  if (k < 0 || !env_.disc_file) return;
  const std::string& path = replays_[(size_t)k].path;
  if (path != preview_want_) { preview_want_ = path; preview_want_since_ = time_; }
  if (path != preview_path_ && time_ - preview_want_since_ > 0.25) {
    if (portraits_marked_) c.memory_release(portraits_mark_);
    portraits_mark_ = c.memory_mark();
    portraits_marked_ = true;
    for (size_t j = 0; j < 2; ++j) { portraits_[j].reset(); partners_[j].reset(); portrait_character_[j] = -1; }
    portraits_dirty_ = true;   // the replay page loads its own again
    load_preview(c, replays_[(size_t)k]);
  }
  if (path != preview_path_ || !preview_ok_) return;
  // Filling the window inside its frame. Shown at the camera's own shape (MatchCamera::kAspect, 73:60,
  // unstretched; the game stretches it to 4:3), which is close to the window's, so little is cut
  // off at its edges.
  // Out to under the window's edge (drawn over it after): 2 px in keeps the corners inside its rounding.
  const float clip[4] = {x0 + 2, y0 + 2, x1 - 2, y1 - 2};
  const float iw = clip[2] - clip[0], ih = clip[3] - clip[1];
  const float kk = std::max(iw / MatchCamera::kAspect, ih);
  const float w = MatchCamera::kAspect * kk, h = kk, px = std::floor(clip[0] + (iw - w) * 0.5f), py = std::floor(clip[1] + (ih - h) * 0.5f);
  // Black behind the match, as the replay page has: a stage with no fog (Fountain of Dreams) draws
  // no background of its own, and the launcher's would show through.
  c.rect(clip[0], clip[1], clip[2], clip[3], Color(0, 0, 0, 255));
  draw_preview_match(c, px, py, w, h, clip);
}

void Menu::open_replay(size_t index) {
  if (index < replays_.size()) open_replay(replays_[index]);
}
void Menu::open_replay(const replay::Summary& known) {
  if (!env_.replays.stats) return;
  const replay::Summary r = known;
  stats_ = replay::Stats{};
  if (!env_.replays.stats(r.path, stats_) || !stats_.ok) {
    stats_.summary = r;
    replay_message_ = "Its statistics could not be read.";
    replay_message_time_ = time_;
  } else {
    replay_message_.clear();
  }
  replay_tab_ = 0;
  portraits_dirty_ = true;
  reset_timeline();
  enter(replay_page_);
}
void Menu::reset_timeline() {
  timeline_playing_ = cut_ = use_ = false;
  timeline_zoom_ = settings_.timeline_simple ? -1 : 0;
  timeline_simp_ = timeline_zoom_ < 0 ? 1.0f : 0.0f;
  timeline_full_ = false;
  timeline_big_ = 0;
  timeline_light_ = 1;
  timeline_speed_ = 3;
  view_[0] = (float)replay::kFirstFrame;
  view_[1] = (float)std::max(stats_.summary.last_frame, replay::kFirstFrame + 1);
  use_you_ = 0;
  use_still_ = false;
  find_moments();
  // On the first clip mark's highlight, or the match's start.
  moment_ = -1;
  timeline_cursor_ = std::min(0, std::max(stats_.summary.last_frame, replay::kFirstFrame + 1));   // (a replay can end in the countdown)
  for (size_t i = 0; i < moments_.size() && moment_ < 0; ++i)
    if (moments_[i].clip) { moment_ = (int)i; timeline_cursor_ = moments_[i].at(); }
}

// The logging player: the game itself plays the replay in its own window and writes down its state
// every frame, for comparing with the preview. The launcher stays open.
void Menu::play_logged(const std::string& path, bool on_list) {
  std::string message;
  const bool ok = env_.replays.play_logged && env_.replays.play_logged(path, &message);
  if (message.empty()) message = ok ? "Opened in the logging player." : "The logging player is not available.";
  if (env_.sound) env_.sound(ok ? kSoundSelect : kSoundError);
  if (on_list) { list_message_ = message; list_message_time_ = time_; }
  else { replay_message_ = message; replay_message_time_ = time_; }
}

// ---- the timeline (docs/replay-timeline-2026-12-21.md) -----------------------------------------------------------
namespace {
constexpr double kTimelineSpeeds[6] = {0.125, 0.25, 0.5, 1, 2, 4};
constexpr int32_t kTimelineSpan[3] = {0, 1200, 240};   // the frames across the box at each zoom (0: the match)
constexpr int32_t kClipBefore = 480;                   // a clip mark is pressed after the highlight: 8 seconds before it
constexpr int32_t kLabFrames = 3600;                   // the Lab's longest recording (rec_data.h REC_LENGTH)

// The move that hit, by the game's own number (the last attack landed, post-frame update +0x20).
const char* move_name(int move) {
  switch (move) {
    case 1: return "an item";
    case 2: case 3: case 4: return "jab";
    case 5: return "rapid jab";
    case 6: return "dash attack";
    case 7: return "forward tilt";
    case 8: return "up tilt";
    case 9: return "down tilt";
    case 10: return "forward smash";
    case 11: return "up smash";
    case 12: return "down smash";
    case 13: return "neutral air";
    case 14: return "forward air";
    case 15: return "back air";
    case 16: return "up air";
    case 17: return "down air";
    case 18: return "neutral B";
    case 19: return "side B";
    case 20: return "up B";
    case 21: return "down B";
    case 50: case 51: return "getup attack";
    case 52: return "pummel";
    case 53: return "forward throw";
    case 54: return "back throw";
    case 55: return "up throw";
    case 56: return "down throw";
    case 57: case 58: case 59: case 60: return "cargo throw";   // Donkey Kong's, carrying them
    case 61: case 62: return "ledge attack";
    default: return "a move";
  }
}

}  // namespace

void Menu::find_moments() {
  moments_.clear();
  find_lives();
  // A stock lost out of the combo finder's reach (they could act, then died of it): the last combo gets the KO, or the
  // conversion stands for one.
  for (const replay::Conversion& k : stats_.conversions) {
    if (!k.killed) continue;
    replay::Combo* from = nullptr;
    bool there = false;
    for (replay::Combo& q : stats_.combos) {
      if (q.defender != k.defender) continue;
      there |= q.killed && std::abs(q.end - k.end) < 30;
      if (q.attacker == k.attacker && q.start >= k.start - 30 && q.end <= k.end + 1) from = &q;
    }
    if (there) continue;
    if (!from) {
      replay::Combo q;
      q.attacker = k.attacker; q.defender = k.defender; q.start = k.start; q.start_percent = k.start_percent;
      for (const replay::Move& hit : k.moves) q.moves.push_back({hit.frame, hit.move, 1, hit.damage});
      if (q.moves.empty()) q.moves.push_back({k.start, 0, 1, 0});
      q.combo = q.moves.size() < 2;
      stats_.combos.push_back(q);
      from = &stats_.combos.back();
    }
    from->end = k.end;
    from->end_percent = std::max(from->end_percent, k.end_percent);
    from->killed = true;
  }
  for (size_t i = 0; i < stats_.combos.size(); ++i) {
    const replay::Combo& k = stats_.combos[i];
    if (!k.highlight()) continue;
    Moment m;
    m.start = k.start; m.end = k.end; m.combo = (int)i;
    moments_.push_back(m);
  }
  const int32_t first = replay::kFirstFrame;
  for (int port = 0; port < 4; ++port)
    for (int32_t f : stats_.deaths[port]) {
      bool taken = false;
      for (const replay::Conversion& k : stats_.conversions) taken |= k.killed && k.defender == port && std::abs(k.end - f) < 30;
      if (taken) continue;
      Moment m;
      m.start = std::max(first + 30, f - 90); m.end = f; m.port = port;
      moments_.push_back(m);
    }
  for (int32_t f : stats_.summary.clips) {
    Moment m;
    m.start = std::max(first, f - kClipBefore); m.end = f; m.clip = true;
    moments_.push_back(m);
  }
  std::stable_sort(moments_.begin(), moments_.end(), [](const Moment& a, const Moment& b) { return a.at() < b.at(); });
}

int Menu::moment_now() const {
  const int32_t now = timeline_now();
  const auto inside = [now](const Moment& m) { return now >= m.at() && now <= m.end; };
  if (moment_ >= 0 && moment_ < (int)moments_.size() && inside(moments_[(size_t)moment_])) return moment_;
  int clip = -1;
  for (int i = (int)moments_.size() - 1; i >= 0; --i) {
    if (!inside(moments_[(size_t)i])) continue;
    if (!moments_[(size_t)i].clip) return i;
    if (clip < 0) clip = i;
  }
  return clip;
}

void Menu::timeline_view(float out[2]) const {
  const float first = (float)replay::kFirstFrame, last = (float)std::max(stats_.summary.last_frame, replay::kFirstFrame + 1);
  const float span = (float)kTimelineSpan[std::max(0, timeline_zoom_)];
  if (span <= 0 || span >= last - first) { out[0] = first; out[1] = last; return; }
  out[0] = std::clamp((float)timeline_now() - span * 0.5f, first, last - span);
  out[1] = out[0] + span;
}

std::string Menu::lab_refusal() const {
  int players = 0;
  for (const replay::PlayerSummary& p : stats_.summary.players) players += p.present ? 1 : 0;
  if (!env_.replays.lab) return "Training CE isn't there";
  if (settings_.engine != "native" && !timeline_results_) return "Training CE needs the Native engine";
  if (players != 2) return "The Lab has two fighters";
  if (cut_at_[1] - cut_at_[0] > kLabFrames) return "The Lab records a minute at most";
  return std::string();
}

// A plays and pauses, left and right move by what suits the zoom, the C-stick by a frame or changes the speed, up and
// down go to the moments, Z comes closer, X marks a part and A on it opens the window that uses it.
Outcome Menu::update_timeline(const Buttons& in) {
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  auto say = [this](const std::string& s) { replay_message_ = s; replay_message_time_ = time_; };
  const replay::Summary& r = stats_.summary;
  const int32_t first = replay::kFirstFrame, last = std::max(r.last_frame, first + 1);
  // The box glides to where the zoom wants it.
  {
    float want[2];
    timeline_view(want);
    const float frames = (float)std::clamp((time_ - view_time_) * 60.0, 0.0, 30.0), k = 1.0f - std::pow(0.75f, frames);
    if (in.up || in.down || in.left || in.right || in.a || in.b || in.x || in.y || in.z || in.l || in.r || in.c_up || in.c_down || in.c_left || in.c_right) timeline_pressed_ = time_;
    const auto toward = [frames](float& v, bool on, float up, float down) { v = std::clamp(v + (on ? frames / up : -frames / down), 0.0f, 1.0f); };
    toward(timeline_big_, timeline_full_, 14, 14);
    toward(timeline_simp_, timeline_zoom_ < 0, 12, 12);
    toward(timeline_light_, !timeline_playing_ || cut_ || use_ || time_ - timeline_pressed_ < 2.5, 5, 20);
    view_time_ = time_;
    for (int i = 0; i < 2; ++i) view_[i] = std::fabs(want[i] - view_[i]) < 0.5f ? want[i] : view_[i] + (want[i] - view_[i]) * k;
  }
  if (use_) {
    const std::vector<int> v = sides(r);
    const int you = std::clamp(use_you_, 0, std::max(0, (int)v.size() - 1));
    if (in.up || in.down) { use_row_ = (use_row_ + (in.down ? 1 : 4)) % 5; sound(kSoundMove); return Outcome::None; }
    if ((in.left || in.right || in.a) && use_row_ < 2) {
      if (use_row_ == 0 && v.size() == 2) use_you_ = 1 - you;
      else if (use_row_ == 1) use_still_ = !use_still_;
      sound(kSoundMove);
      return Outcome::None;
    }
    if (in.b) { use_ = false; sound(kSoundBack); return Outcome::None; }
    if (!in.a) return Outcome::None;
    const int32_t a = cut_at_[0], b = cut_at_[1];
    std::string why;
    if (r.path.empty()) { say("Its replay isn't saved yet"); sound(kSoundError); return Outcome::None; }
    if (use_row_ == 4) {
      const std::string saved = env_.replays.save_clip ? env_.replays.save_clip(r.path, a, b, &why) : std::string();
      if (saved.empty()) { say("Not saved: " + (why.empty() ? std::string("no clip folder") : why)); sound(kSoundError); return Outcome::None; }
      const size_t slash = saved.find_last_of("/\\");
      say("Saved " + replay::clock(b - a) + " as " + (slash == std::string::npos ? saved : saved.substr(slash + 1)));
    } else {
      why = lab_refusal();
      const bool now = use_row_ == 2;
      if (why.empty() && now) why = practice_refusal_;
      if (why.empty() && !env_.replays.lab(r.path, a, b, v[(size_t)you], use_still_, now, &why) && why.empty()) why = "It could not be written";
      if (!why.empty()) { say(why); sound(kSoundError); return Outcome::None; }
      if (now) {
        sound(kSoundSelect);
        use_ = cut_ = false;
        if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
        return Outcome::Play;
      }
      say("Saved to the Lab's recordings");
    }
    sound(kSoundSelect);
    use_ = cut_ = false;
    return Outcome::None;
  }
  // Playing: the cursor goes along with it (and stops at the end); a jump keeps it playing from there.
  if (timeline_playing_) {
    timeline_cursor_ = timeline_now();
    if (timeline_cursor_ >= last) timeline_playing_ = false;
  }
  auto go = [&](int32_t to) {
    timeline_cursor_ = std::clamp(to, first, last);
    if (cut_) {
      cut_at_[cut_end_ ? 1 : 0] = timeline_cursor_;
      if (cut_at_[0] > cut_at_[1]) { std::swap(cut_at_[0], cut_at_[1]); cut_end_ = !cut_end_; }
    }
    if (timeline_playing_) { timeline_from_ = timeline_cursor_; timeline_since_ = time_; }
  };
  if (in.c_left || in.c_right) {
    timeline_playing_ = false;
    go(timeline_cursor_ + (in.c_right ? 1 : -1));
    return Outcome::None;
  }
  const int32_t step = timeline_zoom_ == 2 ? 10 : timeline_zoom_ == 1 ? 30 : 60;
  if (in.left || in.right) { go(timeline_cursor_ + (in.right ? step : -step)); sound(kSoundMove); }
  if (in.z) {
    timeline_zoom_ = timeline_zoom_ < 2 ? timeline_zoom_ + 1 : -1;
    settings_.timeline_simple = timeline_zoom_ < 0;
    sound(kSoundMove);
    return Outcome::None;
  }
  if (cut_) {
    if (in.l || in.r) { cut_end_ = in.r; timeline_cursor_ = cut_at_[cut_end_ ? 1 : 0]; sound(kSoundMove); return Outcome::None; }
    if (in.b) { cut_ = false; sound(kSoundBack); return Outcome::None; }
    if (in.a) {
      if (cut_at_[1] - cut_at_[0] < 60) { say("At least a second is needed"); sound(kSoundError); return Outcome::None; }
      use_ = true;
      use_row_ = 2;
      use_since_ = time_;
      sound(kSoundSelect);
    }
    return Outcome::None;
  }
  if (in.c_up || in.c_down) {
    timeline_speed_ = std::clamp(timeline_speed_ + (in.c_up ? 1 : -1), 0, 5);
    if (timeline_playing_) { timeline_from_ = timeline_cursor_; timeline_since_ = time_; }
    sound(kSoundMove);
    return Outcome::None;
  }
  if (in.a) {
    timeline_playing_ = !timeline_playing_;
    if (timeline_playing_) timeline_pressed_ = -100;   // over the full picture it dims at once
    if (timeline_playing_) go(timeline_cursor_ >= last ? first : timeline_cursor_);   // played to the end: again from the start
    sound(kSoundSelect);
    return Outcome::None;
  }
  if (in.up || in.down) {
    int to = -1;
    if (in.down) { for (size_t i = 0; i < moments_.size() && to < 0; ++i) if (moments_[i].at() > timeline_cursor_) to = (int)i; }
    else {
      const int32_t before = timeline_cursor_ - (timeline_playing_ ? 45 : 0);   // playing, twice in a row goes back two
      for (int i = (int)moments_.size() - 1; i >= 0 && to < 0; --i) if (moments_[(size_t)i].at() < before) to = i;
    }
    if (to >= 0) { moment_ = to; go(moments_[(size_t)to].at()); sound(kSoundMove); } else sound(kSoundError);
    return Outcome::None;
  }
  if (in.x) {
    const int m = moment_now();
    timeline_playing_ = false;
    cut_ = true;
    cut_end_ = m < 0;
    if (m < 0) { cut_at_[0] = timeline_cursor_; cut_at_[1] = std::min(last, timeline_cursor_ + 300); }
    else {
      const Moment& k = moments_[(size_t)m];
      const int32_t around = k.clip ? 0 : 60;
      cut_at_[0] = std::max(first, k.start - around);
      cut_at_[1] = std::min(last, k.end + around);
      const int who = k.combo >= 0 ? stats_.combos[(size_t)k.combo].attacker : -1;
      const std::vector<int> v = sides(r);
      for (size_t i = 0; i < v.size() && i < 2; ++i) if (v[i] == who) use_you_ = (int)i;
    }
    timeline_cursor_ = cut_at_[cut_end_ ? 1 : 0];
    sound(kSoundSelect);
  }
  return Outcome::None;
}

int32_t Menu::timeline_now() const {
  if (!timeline_playing_) return timeline_cursor_;
  const int32_t last = std::max(stats_.summary.last_frame, replay::kFirstFrame + 1);
  const double ahead = std::max(0.0, (time_ - timeline_since_) * 60.0 * kTimelineSpeeds[timeline_speed_] + std::min(0.5, 0.5 * kTimelineSpeeds[timeline_speed_]));   // (as preview_frame)
  return (int32_t)std::min<int64_t>((int64_t)timeline_from_ + (int64_t)ahead, last);
}

Outcome Menu::update_replay(const Buttons& in) {
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  constexpr int kTabs = 4;
  if (in.y && !use_ && (timeline_full_ || timeline_can_fill())) {   // the match over the whole picture, and back
    timeline_full_ = !timeline_full_;
    sound(timeline_full_ ? kSoundSelect : kSoundBack);
    return update_timeline(in);
  }
  if (replay_tab_ == 3 && (cut_ || use_)) return update_timeline(in);   // L and R pick the part's start and end
  if ((in.l || in.r) && timeline_full_) return update_timeline(in);     // (no tabs there)
  if (in.l || in.r) {
    replay_tab_ = (replay_tab_ + (in.r ? 1 : kTabs - 1)) % kTabs;
    if (timeline_playing_) { timeline_cursor_ = timeline_now(); timeline_playing_ = false; }
    sound(kSoundMove);
    return Outcome::None;
  }
  if (in.start) {
    sound(kSoundSelect);
    if (settings_key(settings_) != save_snapshot_ && env_.save) env_.save();
    return Outcome::Play;
  }
  const replay::Summary& r = stats_.summary;
  if (in.y) { play_logged(r.path, false); return Outcome::None; }
  if (replay_tab_ == 3) {
    const Outcome o = update_timeline(in);
    if (o != Outcome::None || !in.b) return o;
    if (timeline_zoom_ > 0) { timeline_zoom_ = 0; sound(kSoundBack); return Outcome::None; }
    if (timeline_full_) { timeline_full_ = false; sound(kSoundBack); return Outcome::None; }
  } else if (in.left || in.right) {
    replay_tab_ = (replay_tab_ + (in.right ? 1 : kTabs - 1)) % kTabs;
    sound(kSoundMove);
  }
  if (in.b) { sound(kSoundBack); return leave(); }
  return Outcome::None;
}

// ---------------------------------------------------------------- portraits.ini
namespace {
// Section names by external character id.
const char* const kPortraitNames[26] = {"falcon", "donkey_kong", "fox", "game_and_watch", "kirby", "bowser", "link", "luigi", "mario",
                                        "marth", "mewtwo", "ness", "peach", "pikachu", "ice_climbers", "jigglypuff", "samus", "yoshi",
                                        "zelda", "sheik", "falco", "young_link", "dr_mario", "roy", "pichu", "ganondorf"};
}  // namespace

std::string portraits_ini_template() {
  std::string t =
      "; The fighters on the replay page, adjusted per character, the left portrait and the right one\r\n"
      "; apart. Change a number, save, and open a replay again (no rebuild). Delete this file to get it\r\n"
      "; back as it was. A section without .left or .right (such as [fox]) sets both.\r\n"
      ";   zoom  how close: 1 as the versus screen sizes it, 1.2 is 20% closer, 0.8 further away\r\n"
      ";   x     moves the fighter towards the middle of the page (+) or the screen's edge (-), in percent of the panel's width\r\n"
      ";   y     moves the fighter up (+) or down (-), in percent of the panel's height\r\n"
      ";   turn  turns the fighter, in degrees: + faces it more towards the middle of the page\r\n"
      ";   pose  which versus screen pose: left (the one the left side has) or right\r\n"
      ";   flip  1 mirrors the fighter left to right, 0 leaves it as it is\r\n";
  for (const char* name : kPortraitNames)
    for (int side = 0; side < 2; ++side) {
      const char* s = side == 0 ? "left" : "right";
      t += std::string("\r\n[") + name + "." + s + "]\r\nzoom = 1\r\nx = 0\r\ny = 0\r\nturn = 0\r\npose = " + s + "\r\nflip = 0\r\n";
    }
  return t;
}

std::vector<PortraitTweak> parse_portraits_ini(const std::string& text) {
  std::vector<PortraitTweak> out(52);
  int current = -1, sides = 0;   // the character, and which sides the section sets (bit 0 left, 1 right)
  auto trim = [](std::string v) {
    const size_t a = v.find_first_not_of(" \t\r"), b = v.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
  };
  auto lower = [](std::string v) { for (char& ch : v) ch = (char)std::tolower((unsigned char)ch); return v; };
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(at, end - at);
    at = end + 1;
    if (const size_t c = line.find(';'); c != std::string::npos) line.resize(c);
    line = trim(line);
    if (line.empty()) continue;
    if (line.front() == '[') {
      const size_t close = line.find(']');
      std::string name = lower(trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)));
      sides = 3;
      if (const size_t dot = name.rfind('.'); dot != std::string::npos) {
        const std::string which = name.substr(dot + 1);
        name.resize(dot);
        sides = which == "left" ? 1 : which == "right" ? 2 : 0;
      }
      current = -1;
      for (int i = 0; i < 26; ++i) if (name == kPortraitNames[i]) current = i;
      continue;
    }
    const size_t eq = line.find('=');
    if (current < 0 || !sides || eq == std::string::npos) continue;
    const std::string key = lower(trim(line.substr(0, eq))), value = lower(trim(line.substr(eq + 1)));
    char* stop = nullptr;
    const float v = std::strtof(value.c_str(), &stop);
    const bool number = stop != value.c_str() && std::isfinite(v);
    for (int side = 0; side < 2; ++side) {
      if (!(sides & (1 << side))) continue;
      PortraitTweak& tw = out[(size_t)current * 2 + (size_t)side];
      if (key == "pose") {
        if (value == "left" || value == "l" || value == "0") tw.pose = 0;
        else if (value == "right" || value == "r" || value == "1") tw.pose = 1;
      } else if (key == "flip") {
        tw.flip = value == "1" || value == "yes" || value == "true" || value == "on";
      } else if (!number) {
        continue;
      } else if (key == "zoom") tw.zoom = std::clamp(v, 0.2f, 5.0f);
      else if (key == "x") tw.x = std::clamp(v, -200.0f, 200.0f);
      else if (key == "y") tw.y = std::clamp(v, -200.0f, 200.0f);
      else if (key == "turn") tw.turn = std::clamp(v, -360.0f, 360.0f);
    }
  }
  return out;
}

void Menu::draw_portrait(Canvas& c, size_t side, float x0, float y0, float x1, float y1) const {
  FighterModel* f = side < 2 ? portraits_[side].get() : nullptr;
  if (!f) return;
  const float t = (float)(time_ - portraits_since_) * 60.0f;
  View3D view;
  view.x = x0; view.y = y0; view.w = x1 - x0; view.h = y1 - y0;
  // The classic mode versus screen: the fighter where that screen stands it, at its size, in its
  // pose for this side, lit by its lights and seen by its camera. The panel shows the part of that
  // camera's picture around the side's place, as tall as kWindow game units: one size for everyone,
  // so the fighters keep the sizes the versus screen gives them (a big one runs off the panel).
  if (versus_.loaded() && f->has_intro()) {
    float pos[3], scale[3];
    versus_.place((int)side, portrait_character_[side], pos, scale, f->scale());
    // portraits.ini's adjustments for this character ("towards the middle" is +x on the left, -x on the right).
    const int ch = portrait_character_[side];
    const size_t ti = (size_t)std::max(0, ch) * 2 + side;
    const PortraitTweak tw = ch >= 0 && ti < portrait_tweaks_.size() ? portrait_tweaks_[ti] : PortraitTweak{};
    const int pose = tw.pose >= 0 ? tw.pose : (int)side;   // either side's versus screen pose, in either slot
    const float inward = side == 0 ? 1.0f : -1.0f;
    const float yaw = tw.turn * inward * (tw.flip ? -1.0f : 1.0f) * 3.14159265f / 180.0f;
    f->set_flip(tw.flip);
    f->place_scene(pos, scale, yaw);
    f->pose_intro(t, pose);
    FighterModel* nana = partners_[side].get();
    if (nana && nana->has_intro()) {   // the Ice Climbers' second stands where Popo does (fn_8018325C)
      nana->set_flip(tw.flip);
      nana->place_scene(pos, scale, yaw);
      nana->pose_intro(t, pose);
    }
    view.view = View3D::look_at(versus_.eye, versus_.interest);
    view.near_z = versus_.near_z; view.far_z = versus_.far_z;
    view.fov_y = versus_.fov; view.aspect = versus_.aspect;
    // The panel's floor: the lowest joint of the pose the intro ends in (Popo's or Nana's), worked
    // out once, so every fighter stands on the bottom of its panel whatever its offsets.
    float* box = portrait_box_[side];
    // Sideways it centres on the head (between both heads for the Ice Climbers), so a fighter that
    // reaches past the panel's sides, with a long sword or a big body, keeps its face in the middle.
    float* head = portrait_head_[side];
    if (box[0] > box[3]) {
      f->pose_intro(1e6f, pose);
      f->model().bounds(box, box + 3);
      if (!f->head(head)) for (int k = 0; k < 3; ++k) head[k] = (box[k] + box[3 + k]) * 0.5f;   // Kirby, Jigglypuff: all head
      if (nana && nana->has_intro()) {
        float lo[3], hi[3], h2[3];
        nana->pose_intro(1e6f, pose);
        nana->model().bounds(lo, hi);
        for (int k = 0; k < 3; ++k) { box[k] = std::min(box[k], lo[k]); box[3 + k] = std::max(box[3 + k], hi[k]); }
        if (nana->head(h2)) for (int k = 0; k < 3; ++k) head[k] = (head[k] + h2[k]) * 0.5f;
        nana->pose_intro(t, pose);
      }
      f->pose_intro(t, pose);
    }
    const float floor_point[3] = {pos[0], box[1], pos[2]};
    float pv[3];
    view.view.apply(floor_point, pv);
    const float depth = std::max(1.0f, -pv[2]);
    // kWindow game units tall, from kBelow under that floor; as wide as the panel's shape allows,
    // with the versus screen's pixel shape (its projection's aspect against the 4:3 picture).
    constexpr float kWindow = 20.0f, kBelow = 1.2f;
    const float width = kWindow * (view.w / view.h) * (versus_.aspect / (4.0f / 3.0f));
    // A tall fighter (Zelda, Ganondorf, Peach) would lose its head off the top: then the window rises
    // to keep the head in (kHeadroom above the head's joint, at the fighter's scale) and the legs go.
    float hv[3];
    view.view.apply(head, hv);
    const float head_depth = std::max(1.0f, -hv[2]);
    constexpr float kHeadroom = 4.5f;
    float bottom = pv[1] - kBelow;
    const float head_top = (hv[1] + kHeadroom * scale[1]) * depth / head_depth;   // at the floor's depth
    if (head_top > bottom + kWindow) bottom = head_top - kWindow;
    view.windowed = true;
    view.bottom = bottom / depth;
    view.top = (bottom + kWindow) / depth;
    const float centre = hv[0] / head_depth;   // the head's direction, as a tangent
    view.left = centre - width * 0.5f / depth;
    view.right = centre + width * 0.5f / depth;
    // Closer or further about the head; then moved (the window goes the other way).
    {
      const float hy = hv[1] / head_depth, z = tw.zoom > 0.01f ? tw.zoom : 1.0f;
      view.left = centre + (view.left - centre) / z; view.right = centre + (view.right - centre) / z;
      view.bottom = hy + (view.bottom - hy) / z; view.top = hy + (view.top - hy) / z;
      const float dx = (view.right - view.left) * tw.x * 0.01f * inward, dy = (view.top - view.bottom) * tw.y * 0.01f;
      view.left -= dx; view.right -= dx; view.bottom -= dy; view.top -= dy;
    }
    if (!versus_.lights.empty()) view.lights = &versus_.lights;
    if (nana && nana->has_intro()) nana->draw(c, view, pose);
    f->draw(c, view, pose);   // what it holds goes with the pose (Dr. Mario's pill is the right side's)
    return;
  }
  // No versus screen pose: the results screen's idle (else Wait), turned a little towards the middle
  // of the page and framed on its own size.
  const float yaw = side == 0 ? 0.6f : -0.6f;
  f->place_turned(0, 0, yaw);
  if (!f->pose_results(t)) f->pose_action(14, t);
  float* box = portrait_box_[side];
  if (box[0] > box[3]) {
    if (!f->pose_results(0)) f->pose_action(14, 0);
    f->model().bounds(box, box + 3);
    if (!f->pose_results(t)) f->pose_action(14, t);
  }
  const float* lo = box;
  const float* hi = box + 3;
  const float height = std::max(4.0f, hi[1] - lo[1]), width = std::max(4.0f, hi[0] - lo[0]);
  view.aspect = view.w / view.h;
  view.fov_y = 30.0f;
  const float mid = lo[1] + height * 0.5f, cx = (lo[0] + hi[0]) * 0.5f, cz = (lo[2] + hi[2]) * 0.5f;
  const float tf = std::tan(15.0f * 3.14159265f / 180.0f);
  const float dist = std::max(height * 0.5f / tf, width * 0.5f / (tf * view.aspect)) * 1.05f;
  const float eye[3] = {cx, mid, cz + dist};
  const float at[3] = {cx, mid, cz};
  view.view = View3D::look_at(eye, at);
  view.near_z = dist * 0.2f; view.far_z = dist * 4.0f;
  if (!versus_.lights.empty()) view.lights = &versus_.lights;
  f->draw(c, view, -1);
}

// The camera, a step a frame on from where it stopped, to `last`. Each subject's action the frame before (a
// respawn remakes it), and where each respawn platform stops (the camera frames that place while the fighter
// rides down).
void Menu::preview_camera_to(int32_t last) const {
  const replay::Frames& fr = preview_frames_;
  for (int32_t frame = fr.first + (int32_t)preview_views_.size(); frame <= last; ++frame) {
    int subject = 0;
    for (int port = 0; port < 4; ++port) {
      for (int follower = 0; follower < 2; ++follower) {
        const replay::FighterFrame* f = fr.at(port, follower, frame);
        const PreviewFighter* pf = nullptr;
        for (const PreviewFighter& p : preview_fighters_)
          if (p.port == port && p.follower == follower && (!pf || (f && p.kind == f->character))) pf = &p;
        if (!pf) continue;
        if ((size_t)subject >= preview_cam_action_.size()) preview_cam_action_.resize((size_t)subject + 1, -1);
        // By the action's camera callback (ftmotionstates.c): none for the blast-zone KOs and
        // Sleep (the subject stays put), ftCamera_80076320 for the star KOs and falls onto the
        // screen, ftCo_Rebirth_Cam on the respawn platform, ftCamera_UpdateCameraBox otherwise.
        // Checked frame by frame against the game's own camera (state log): the box is ftData's
        // as it is (the game scales it by the fighter's x34_scale, 1 but for a mushroom).
        const int a = f ? f->action : -1;
        int mode = MatchCamera::kTrack;
        float x = f ? f->x : 0.0f, y = f ? f->y : 0.0f;
        if (!f || a == 0x0B) mode = MatchCamera::kOut;   // (Slippi writes no frames for one that is out)
        else if (a <= 3 || a == 0xED || a == 0x131 || a == 0x132 || ((a == 0xDD || a == 0xF1) && MatchCamera::kirby_up_throw(fr, port, follower, frame)))
          mode = MatchCamera::kFrozen;   // (the rebound, the Warp Star, Kirby's up throw)
        else if (a <= 10) mode = MatchCamera::kTop;
        else if (a == 0x0C) {
          mode = MatchCamera::kRebirth;
          preview_cam_.rebirth_place(fr, port, follower, frame, x, y);
        }
        const bool reset = a == 0x0C && preview_cam_action_[(size_t)subject] != 0x0C;
        if (f || preview_cam_action_[(size_t)subject] >= 0)
          preview_cam_.track(subject, x, y, f ? f->facing : 1.0f, pf->box, 1.0f, mode, reset);
        preview_cam_action_[(size_t)subject] = a;
        ++subject;
      }
    }
    // The projectiles that pull the camera (PK Thunder, PK Flash, Din's Fire).
    preview_cam_.items_begin();
    if ((size_t)(frame - fr.first) < fr.items.size())
      for (const replay::ItemFrame& it : fr.items[(size_t)(frame - fr.first)])
        preview_cam_.item(it.spawn, MatchCamera::item_camera_state(it.kind), it.x, it.y);
    preview_cam_.items_end();
    {
      float sx = 0, sy = 0, box[4] = {-1, 1, 1, -1};
      const bool on = preview_stage_.camera_subject(frame, sx, sy, box);
      preview_cam_.stage_subject(on, sx, sy, box);
    }
    preview_cam_.step(frame == fr.first);
    preview_views_.push_back(preview_cam_.view());
  }
}

// The camera's view of frame `i` (from the first), moved by the shakes asked for by then (load_preview's comment).
void Menu::shake_view(size_t i, const std::vector<std::pair<int32_t, int>>& quakes) const {
  const StageCamera& sc = preview_stage_.camera();
  const auto& loops = preview_stage_.loop_quakes();
  const int32_t frame = preview_frames_.first + (int32_t)i;
  int best = 0;
  float off[2] = {0, 0};
  for (const auto& q : quakes) {
    if (q.first > frame) break;
    float o[2];
    if (q.second >= best && preview_stage_.quake(q.second, (float)(frame - q.first - 1), o)) { best = q.second; off[0] = o[0]; off[1] = o[1]; }
  }
  if (!best)
    for (const auto& q : loops)   // it goes 10 frames after it was last asked for (Camera_UpdateQuakes)
      if (frame > q.first && frame <= q.second + 10 && preview_stage_.quake(0, (float)(frame - q.first - 1), off, true)) best = 1;
  if (!best) return;
  MatchCamera::View& v = preview_views_[i];
  const float half_h = v.dist * std::tan(0.5f * v.fov * 0.0174532925f);
  const float span = sc.max_distance - sc.min_distance;
  const float ratio = span < 0.001f ? 0.5f : (v.dist - sc.min_distance) / span;
  const float fy = ratio * (0.6f - 1.0f) + 1.0f, fx = ratio * (0.6f - 1.0f) + 1.0f;
  const float dx = fx * (10.0f * off[0] * MatchCamera::kAspect * half_h / 320.0f);
  const float dy = fy * (10.0f * off[1] * half_h / 240.0f);
  v.eye[0] += dx; v.interest[0] += dx;
  v.eye[1] += dy; v.interest[1] += dy;
}

// The match preview: loaded with the replay's fighters (the same memory mark), the camera worked out
// for every frame at once (it only ever moves forward, a step a frame).
void Menu::load_preview(Canvas& c, const replay::Summary& r) const {
  preview_ok_ = false;
  prepared_frame_ = INT32_MIN;   // what prepare_preview posed this frame was the old replay's
  prepared_shown_.clear();
  prepared_shadows_.clear();
  preview_path_ = r.path;
  preview_since_ = time_;
  preview_fighters_.clear();
  preview_views_.clear();
  preview_frames_ = replay::Frames{};
  if (!replay::load_frames(r.path, preview_frames_) || !preview_frames_.ok) return;
  load_preview_match(c, r, false);
}

void Menu::load_preview_match(Canvas& c, const replay::Summary& r, bool live) const {
  if (load_preview_models(c, r, live)) finish_preview_match(c, r, live);
}

// The stage and the fighters from the disc (live: and the HUD). Live, this runs on its own thread (live_step): it
// reads only the frames' header (stage, rules, timer: set once, at the game start), never the frames themselves,
// which the game's thread is still adding to.
bool Menu::load_preview_models(Canvas& c, const replay::Summary& r, bool live) const {
  FighterFiles files;
  files.disc_file = env_.disc_file;
  files.dol_read = env_.dol_read;
  // Live: the players' own skins, put over the disc's files as they are read (`color`: an added costume becomes its base).
  auto worn = [&](int port, int subject, int kind, int& color) {
    FighterFiles f = files;
    std::function<void(const char*, std::vector<uint8_t>&)> paint;
    if (live && env_.room_look && env_.room_look(port, subject, kind, color, paint))
      f.disc_file = [disc = env_.disc_file, paint](const char* name, std::vector<uint8_t>& out) {
        if (!disc(name, out)) return false;
        paint(name, out);
        return true;
      };
    return f;
  };
  int no_color = 0;
  // A stage that doesn't load (a changed disc) leaves the fighters on an empty one.
  preview_stage_.load(c, worn(-1, -1, -1, no_color), preview_frames_.stage, live ? nullptr : &preview_frames_);
  {
    std::vector<uint8_t> white((size_t)kShadowSize * kShadowSize * 2, 0xFF);
    for (Texture& t : shadow_image_) {
      t = Texture();
      const uint32_t at = c.upload_raw(white.data(), white.size());
      if (at) { t.addr = at; t.width = kShadowSize; t.height = kShadowSize; t.format = 4; }
    }
  }
  // A model for every character a port shows in the match (Zelda and Sheik both, when it turns).
  auto external_of = [](int kind) {
    for (int ch = 0; ch < 27; ++ch) if (FighterModel::internal_kind(ch) == kind) return ch;
    return -1;
  };
  for (int port = 0; port < 4; ++port) {
    for (int follower = 0; follower < 2; ++follower) {
      std::vector<int> kinds;
      if (!live)
        for (const replay::FighterFrame& f : preview_frames_.fighters[port][follower])
          if (f.have && std::find(kinds.begin(), kinds.end(), f.character) == kinds.end()) kinds.push_back(f.character);
      if (live && r.players[port].present) {   // the frames are still to come: the game start's character (and Sheik or Zelda)
        const int ch = r.players[port].character;
        if (follower == 0 && ch >= 0) {
          kinds.push_back(FighterModel::internal_kind(ch));
          if (ch == 18 || ch == 19) kinds.push_back(FighterModel::internal_kind(ch == 18 ? 19 : 18));   // Zelda, Sheik
        }
        if (follower == 1 && ch == 14) kinds.push_back(FighterModel::internal_kind(FighterModel::kNana));
      }
      for (int kind : kinds) {
        const int ch = follower ? FighterModel::kNana : external_of(kind);
        PreviewFighter pf;
        pf.port = port;
        pf.follower = follower;
        pf.kind = kind;
        pf.model = std::make_unique<FighterModel>();
        int color = r.players[port].color;
        const FighterFiles look = worn(port, ch, kind, color);
        if (ch < 0 || !pf.model->load(c, look, ch, color) || !pf.model->camera_box(pf.box)) continue;
        preview_fighters_.push_back(std::move(pf));
      }
    }
  }
  if (preview_fighters_.empty()) return false;
  if (live) {
    preview_hud_.load(c, files, r, &preview_frames_, true);
    preview_effects_.set_hud_bursts(&preview_hud_.stock_bursts());
    // The effects and every item the fighters in it can bring (or, with items on, that can fall): what of them there is
    // to see, and when, is worked out as the frames come (live_step).
    if (load_preview_effects(c, files)) {
      std::vector<EffectWorld::LiveFighter> roster;
      for (const PreviewFighter& p : preview_fighters_) roster.push_back({p.port, p.follower, p.kind});
      preview_effects_.set_live_match(c, &preview_frames_, preview_lookup(), roster, preview_frames_.items_on);
    }
  }
  return true;
}

FighterLookup Menu::preview_lookup() const {
  return [this](int port, int follower, int kind) -> FighterModel* {
    for (PreviewFighter& p : preview_fighters_)
      if (p.port == port && p.follower == follower && p.kind == kind) return p.model.get();
    return nullptr;
  };
}

// The effects (EfCoData.dat and the characters' effect files, in the same memory as the
// fighters): the hits', the fighters' own and their specials' items. And the stage's own.
bool Menu::load_preview_effects(Canvas& c, const FighterFiles& files) const {
  std::vector<int> kinds;
  for (const PreviewFighter& p : preview_fighters_) kinds.push_back(p.kind);
  const StageCamera& sc = preview_stage_.camera();
  preview_effects_.set_blast_zone(sc.blast_left + sc.centre[0], sc.blast_right + sc.centre[0], sc.blast_top + sc.centre[1],
                                  sc.blast_bottom + sc.centre[1]);
  preview_effects_.set_sound_edges(sc.bottom + sc.centre[1], sc.blast_bottom + sc.centre[1]);
  preview_effects_.set_sound_length(env_.sound_length);
  if (!preview_effects_.load(c, files, kinds)) return false;
  if (preview_stage_.id() >= 0)
    preview_effects_.load_stage(c, preview_stage_.archive(), preview_stage_.base(), preview_stage_.id(), preview_stage_.scale(), preview_stage_.groups());
  preview_effects_.set_ledges(preview_stage_.ledges());
  return true;
}

// After the models: the camera, the stage's match (Pokemon Stadium's screen), the effects, the HUD. On the game's
// thread (it reads the frames).
void Menu::finish_preview_match(Canvas& c, const replay::Summary& r, bool live) const {
  FighterFiles files;
  files.disc_file = env_.disc_file;
  files.dol_read = env_.dol_read;
  // The camera, a step a frame from the first (where the match snaps it).
  preview_cam_ = MatchCamera{};
  preview_cam_.reset(preview_stage_.camera());
  preview_cam_action_.clear();
  const replay::Frames& fr = preview_frames_;
  if (!live) preview_views_.reserve((size_t)(fr.last - fr.first + 1));
  preview_camera_to(live ? fr.first - 1 : fr.last);
  // Pokemon Stadium's screen: the match it shows (the fighters' names, the time left, where each
  // fighter is on the match camera's picture for its close-ups).
  {
    int chars[4];
    for (int p = 0; p < 4; ++p) chars[p] = r.players[p].present ? r.players[p].character : -1;
    preview_stage_.set_match(&preview_frames_, preview_frames_.timer, chars, [this](int port, int32_t frame, float& x, float& y) {
      const replay::Frames& f = preview_frames_;
      const replay::FighterFrame* ff = f.at(port, 0, frame);
      if (!ff || frame < f.first || (size_t)(frame - f.first) >= preview_views_.size()) return false;
      const MatchCamera::View& cv = preview_views_[(size_t)(frame - f.first)];
      const Mtx34 v = View3D::look_at(cv.eye, cv.interest);
      const float at[3] = {ff->x, ff->y + 8.0f, 0.0f};
      float p[3];
      v.apply(at, p);
      if (p[2] > -1.0f) return false;
      const float t = std::tan(cv.fov * 0.5f * 3.14159265f / 180.0f);
      x = 320.0f + p[0] / (-p[2] * t * MatchCamera::kAspect) * 320.0f;
      y = 240.0f - p[1] / (-p[2] * t) * 240.0f;
      return true;
    });
    if (StadiumScreen* screen = preview_stage_.screen()) {
      bool cpu[4];
      for (int p = 0; p < 4; ++p) cpu[p] = r.players[p].present && r.players[p].type == 1;
      screen->set_cpus(cpu);
      for (int p = 0; p < 4; ++p) screen->set_color(p, MatchHud::player_color(r.players[p], p, r.teams));
    }
  }
  // Live (a window over the game): the effects and the HUD were loaded with the models; what the match needs of them
  // comes as it is played (live_step).
  if (live) {
    preview_effects_.set_floors(preview_stage_.floors());
    preview_effects_.set_tree_winds(preview_stage_.tree_winds());
    preview_effects_.set_stage_changes(preview_stage_.bg_changes());
    preview_effects_.set_stage_runs(c, preview_stage_.emitter_runs());
    // A lobby room's match: its players' colours, as the game shows them; the replay list keeps the ports'.
    if (!r.teams && env_.lobby.port_color)   // Team Battle keeps the team colours (the match's own flag too)
      for (int port = 0; port < 4; ++port) {
        const int rgb = env_.lobby.port_color(port);
        preview_hud_.set_player_color(port, rgb);
        if (StadiumScreen* screen = preview_stage_.screen(); screen && rgb >= 0) {
          const uint8_t c3[3] = {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb};
          screen->set_color(port, c3);
        }
        preview_effects_.set_player_color(port, rgb);
      }
    preview_ok_ = true;
    return;
  }
  if (load_preview_effects(c, files)) {
    preview_effects_.set_floors(preview_stage_.floors());
    preview_effects_.set_tree_winds(preview_stage_.tree_winds());
    preview_effects_.set_stage_changes(preview_stage_.bg_changes());
    preview_effects_.set_stage_runs(c, preview_stage_.emitter_runs());
    const FighterLookup fighter = preview_lookup();
    fighter_depths(preview_frames_, fighter);
    preview_effects_.set_match(c, &preview_frames_, fighter, find_hits(fr, fighter));
    // The camera's shakes (Camera_RequestQuake, the stage's quake_model_set): the shake object's
    // offset each frame (grLib_801C9C40; the largest kind wins), turned into a move of the eye and
    // what it looks at by Camera_ApplyQuake (sized to the view at the distance framed, less when
    // far: cm_803BCCA0 +0x54..+0x60). The shake object first moves the camera the frame after the
    // one that asked (its animation's frame 0 moves nothing, so the picture moves two frames on).
    // Checked against the game: every shake of a whole match to 0.005 units (state log).
    const auto quakes = preview_effects_.quakes();
    const auto& loops = preview_stage_.loop_quakes();   // the stage's own, asked for frame after frame
    for (size_t i = 0; i < preview_views_.size() && !(quakes.empty() && loops.empty()); ++i) {
      const int32_t frame = fr.first + (int32_t)i;
      shake_view(i, quakes);
    }
  }
  // The HUD (IfAll's damage, stocks and timer), drawn by its own camera over the match.
  preview_hud_.load(c, files, r, &preview_frames_);
  preview_effects_.set_hud_bursts(&preview_hud_.stock_bursts());
  preview_ok_ = true;
}

// The magnifying glass's pictures (ifMagnify_802FBBDC, the camera of GX link 16). A fighter whose
// camera point (its camera box's x1C: common part 16) landed off the screen (Camera_80030BBC:
// outside 0..640 x 0..480 by the match camera) as it was drawn the frame before gets a bubble (the
// state log: the flag is set as the fighter is drawn, after this camera), placed by where the point
// is now (Fighter x2188, the HUD drawn after the fighters): an orthographic camera of 64x64 pixels looking at that point from z 300,
// 6.4 units a side by 0.125 of its camera box's depth (box +0x50), cleared to the stage's colour for
// where the point is (bilinear between the nine of grGroundParam about the camera's limits), the
// fighter drawn and the picture copied (lb_800122C8) into the bubble's image. Dead fighters have
// none (their flags stop it).
// ---- the room's match as it is played, in a window (solo practice) ----------------------------------------
void Menu::live_join() const {
  if (live_loader_.joinable()) live_loader_.join();
}

void Menu::live_reset(Canvas& c) const {
  live_join();
  if (live_) c.memory_release(live_mark_);   // the last game's models
  live_mark_ = c.memory_mark();
  live_ = std::make_unique<replay::LiveFrames>();
  preview_frames_ = replay::Frames{};
  live_->set_target(&preview_frames_);
  live_loaded_ = false;
  live_shown_ = INT32_MIN;
  preview_ok_ = false;
  prepared_frame_ = INT32_MIN;
  prepared_shown_.clear();
  prepared_shadows_.clear();
  preview_fighters_.clear();
  preview_views_.clear();
  for (MagnifyPrev& m : magnify_prev_) m = MagnifyPrev{};
}

void Menu::live_reload(Canvas& c) const {
  if (!live_) return;
  live_join();
  c.memory_release(live_mark_);
  live_loaded_ = false;
  preview_ok_ = false;
  preview_fighters_.clear();
  preview_views_.clear();   // worked out again from the first frame (the camera needs the fighters' boxes)
}

void Menu::live_feed(const uint8_t* bytes, size_t size) const {
  if (live_) live_->append(bytes, size);
}

bool Menu::live_step(Canvas& c) const {
  if (!live_ || !live_->started()) return false;
  // Once a game: its stage and fighters from the disc, on a thread of their own (the player's Training goes on
  // meanwhile); then the rest here.
  if (!live_loaded_) {
    live_loaded_ = true;
    live_loading_.store(true, std::memory_order_relaxed);
    live_models_ok_ = false;
    const replay::Summary r = live_->summary();
    live_loader_ = std::thread([this, &c, r] {
      live_models_ok_ = load_preview_models(c, r, true);
      live_loading_.store(false, std::memory_order_release);
    });
    return false;
  }
  if (live_loading_.load(std::memory_order_acquire)) return false;
  if (live_loader_.joinable()) {
    live_loader_.join();
    if (live_models_ok_) finish_preview_match(c, live_->summary(), true);
  }
  const replay::Frames& fr = preview_frames_;
  if (!preview_ok_) return false;
  // Each frame once the caster's game can no longer roll it back; joining late, or more than 1.5 s behind (the stream
  // stopped for a while), from the newest: never faster than it was played (the user, 2026-12-23).
  const int32_t target = live_->ended() ? fr.last : std::min(live_->finalized(), fr.last);
  if (target < fr.first) return false;
  const int32_t goal = live_shown_ < fr.first || target - live_shown_ > 90 ? target : std::min(target, live_shown_ + 1);
  // The stage's own events, the hits, the projectiles' and the camera's part of the frames that came. Joined late, a
  // match's worth of them: so many ms of it a frame (the player's own game goes on beside it), and what was shown (at
  // first nothing) until then.
  constexpr double kLiveMs = 3.0;
  const auto from = std::chrono::steady_clock::now();
  for (;;) {
    const int32_t done = fr.first + (int32_t)preview_views_.size() - 1, upto = std::max(done, std::min(goal, done + 2));
    if (preview_stage_.follow_live(upto)) {
      preview_effects_.renew_stage_changes(preview_stage_.bg_changes());
      preview_effects_.renew_stage_runs(c, preview_stage_.emitter_runs());
    }
    preview_effects_.follow_live(preview_frames_, upto);
    preview_hud_.follow(upto);   // (its lost stocks go off among the effects)
    const size_t before = preview_views_.size();
    preview_camera_to(upto);
    for (size_t i = before; i < preview_views_.size(); ++i) shake_view(i, preview_effects_.live_quakes());
    if ((int32_t)preview_views_.size() > goal - fr.first) { live_shown_ = goal; return true; }
    if (preview_views_.size() == before || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() > kLiveMs)
      return live_shown_ >= fr.first;
  }
}

void Menu::live_window(Canvas& c, float x0, float y0, float x1, float y1, float solid, const Texture& under, const Texture* whole) const {
  // The game's picture around the window, kept: the shadows' pictures (larger than the window) are drawn there, and
  // the window lets some of it through.
  constexpr int kX = 640 - kShadowSize, kY = 0;
  const bool through = solid < 1 && whole && *whole;
  if (through) c.copy_picture(0, 0, 640, 480, *whole);
  c.copy_picture(kX, kY, kShadowSize, kShadowSize, under);
  pose_preview(live_shown_, prepared_shown_);
  preview_stage_.update((float)(live_shown_ - preview_frames_.first));
  draw_shadows(c, live_shown_, prepared_shown_, kX, kY, prepared_shadows_);
  prepared_frame_ = live_shown_;
  c.image(under, (float)kX, (float)kY, 640, (float)(kY + kShadowSize), 0, 0, 1, 1);
  live_paint(c, x0, y0, x1, y1);
  const float r = std::min(x1, 640.0f), k = 1.0f / (float)kShadowSize;
  if (through) c.image(*whole, x0, y0, r, y1, x0 / 640, y0 / 480, r / 640, y1 / 480, Color().alpha(1 - solid));
  else if (r > x0 && solid < 1) c.image(under, x0, y0, r, y1, (x0 - kX) * k, (y0 - kY) * k, (r - kX) * k, (y1 - kY) * k, Color().alpha(1 - solid));
}

void Menu::live_paint(Canvas& c, float x0, float y0, float x1, float y1) const {
  const float clip[4] = {x0, y0, x1, y1};
  const float iw = x1 - x0, ih = y1 - y0;
  const float kk = std::max(iw / MatchCamera::kAspect, ih);
  float w = MatchCamera::kAspect * kk, h = kk, px = std::floor(x0 + (iw - w) * 0.5f), py = std::floor(y0 + (ih - h) * 0.5f);
  if (clip_zoom_[0] > 1) {   // an event's example: a part of the picture, larger, never past its edges
    w *= clip_zoom_[0];
    h *= clip_zoom_[0];
    px = std::floor(std::min(std::max((x0 + x1) * 0.5f - w * clip_zoom_[1], x1 - w), x0));
    py = std::floor(std::min(std::max((y0 + y1) * 0.5f - h * clip_zoom_[2], y1 - h), y0));
  }
  c.set_clip(x0, y0, x1, y1);
  c.clear_depth();   // (inside the clip) the game's depth there is not the match's
  c.rect(x0, y0, x1, y1, Color(0, 0, 0, 255));
  draw_preview_match(c, px, py, w, h, clip);
  c.clear_clip();
}

int32_t Menu::preview_frame() const {
  if (live_) return live_shown_;
  const replay::Frames& fr = preview_frames_;
  const int32_t count = (int32_t)preview_views_.size();
  if (count <= 0) return fr.first;
  // On the Timeline tab, the frame under the cursor; otherwise the match plays on a loop.
  if (replay_tab_ == 3) return std::min(std::max(timeline_now(), fr.first), fr.first + count - 1);
  // (Half a frame in: a screen's frames come a little early or late, and on the edge between two of the match's that
  // skipped one and showed the next twice, its sounds in pairs.)
  return fr.first + (int32_t)((int64_t)((time_ - preview_since_) * 60.0 + 0.5) % count);
}

// The effects stepped to this frame first (stepping poses the fighters at the frames it runs),
// then the fighters posed for it (once: their capes and tails swing a step each time).
void Menu::pose_preview(int32_t frame, std::vector<const PreviewFighter*>& shown) const {
  const replay::Frames& fr = preview_frames_;
  shown.clear();
  preview_effects_.want_sounds(env_.heard && !live_ && settings_.replay_audio < 2);
  if (live_) preview_effects_.seek_live(frame, fr.first);
  else preview_effects_.seek(frame, fr.first);
  for (int port = 0; port < 4; ++port) {
    for (int follower = 0; follower < 2; ++follower) {
      const replay::FighterFrame* f = fr.at(port, follower, frame);
      // Dead or asleep: not on the stage, but for a star KO's flight into the background.
      float on_screen[3];
      const bool fallen = f && screen_ko_place(fr, port, follower, frame, on_screen);   // a fall onto the screen
      if (!f || (f->action <= 0x0B && !fallen && !star_ko_depth(fr, port, follower, frame, nullptr))) continue;
      // Waiting to come in (Entry): the game keeps the fighter invisible (Fighter x221E_b0, set on
      // every Entry frame of the state logs) until EntryStart's beam brings it in.
      if (f->action == 0x142) continue;
      for (const PreviewFighter& p : preview_fighters_) {
        if (p.port != port || p.follower != follower || p.kind != f->character) continue;
        pose_replay_fighter(*p.model, fr, port, follower, frame, true);   // with the cape and tail swinging
        // Fallen onto the screen: in front of the camera, facing it (ftDrawCommon_80080E18,
        // ftCo_800D4580's turn of pi), wherever the replay has the fighter.
        if (fallen && (size_t)(frame - fr.first) < preview_views_.size()) {
          const MatchCamera::View& cv = preview_views_[(size_t)(frame - fr.first)];
          float world[3];
          View3D::look_at(cv.eye, cv.interest).inverse().apply(on_screen, world);
          p.model->place_free(world, 3.14159265f);
        }
        // Its colour animation (a hit's flash, a burn's flicker, invincibility's blink).
        ColorOverlay3D overlay;
        p.model->model().set_color_overlay(preview_effects_.color_overlay(port, follower, overlay) ? &overlay : nullptr);
        shown.push_back(&p);
        break;
      }
    }
  }
}

// Before anything of the frame is drawn: when the preview was shown the frame before, its frame is
// posed and the shadows' pictures are drawn at the picture's top left and copied (cleared after), so
// they are full size whatever the preview's size.
void Menu::prepare_preview(Canvas& c) const {
  prepared_frame_ = INT32_MIN;
  const bool was_shown = preview_shown_;
  preview_shown_ = false;
  if (!was_shown || !preview_ok_ || env_.live || preview_views_.empty()) return;
  // Not when this frame loads a replay's models again (the replay page opened, or another replay
  // highlighted on the list): that frees the memory the old models, and so this frame's drawing
  // of them, read from, before the frame's commands run.
  if (page_ == replay_page_) {
    if (portraits_dirty_) return;
  } else {
    const int k = replay_row(*pages_[page_]);
    if (k < 0 || replays_[(size_t)k].path != preview_path_) return;
  }
  const int32_t frame = preview_frame();
  pose_preview(frame, prepared_shown_);
  // The stage's lights at this frame (the shadow light may be animated).
  preview_stage_.update((float)(frame - preview_frames_.first));
  draw_shadows(c, frame, prepared_shown_, 0, 0, prepared_shadows_);
  prepared_frame_ = frame;
}

// lbShadow_8000F38C: each fighter seen from the shadow light, from as far as the light is (100 at
// least), straight at the fighter's camera point (its CmSubject's bone_pos: common part 16), with an
// orthographic camera 1.2 times its camera box's depth each way; the fighter flat in the stage's
// shadow grey on white (HSD_ShadowStartRender, its edge kept white by the scissor), the picture's
// coordinates from the world by the light's view and MTXLightOrtho (0.45 each way about the middle).
// With the platform it enters or respawns on. Not for a follower (ftLib_CastsShadow: Nana casts
// none) or a fighter off the stage.
void Menu::draw_shadows(Canvas& c, int32_t frame, const std::vector<const PreviewFighter*>& shown, int rx, int ry,
                        std::vector<Shadow3D>& out) const {
  out.clear();
  float L[3];
  if (!preview_stage_.shadow_light(L)) return;
  const int n = kShadowSize;
  const float len = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
  if (len < 0.001f) return;
  if (len < 100.0f) for (float& v : L) v *= 100.0f / len;
  const bool flat_up = L[0] * L[0] + L[2] * L[2] <= 0.0000010000001f;
  const uint8_t grey = (uint8_t)std::clamp(preview_stage_.shadow_grey(), 0, 255);
  const replay::Frames& fr = preview_frames_;
  for (const PreviewFighter* pf : shown) {
    const PreviewFighter& p = *pf;
    if (p.follower || p.port < 0 || p.port >= 4 || !shadow_image_[p.port]) continue;
    const replay::FighterFrame* f = fr.at(p.port, 0, frame);
    if (!f || f->action <= 0x0A) continue;
    float at[3];   // the camera's bone (lbShadow_8000F38C: the camera subject's bone_pos)
    if (!p.model->camera_bone_pos(at)) continue;
    const float eye[3] = {at[0] + L[0], at[1] + L[1], at[2] + L[2]};
    float box[6] = {0, 0, 0, 0, 0, 12.5f};
    p.model->camera_box(box);
    const float e = 1.2f * box[5];
    View3D sv;
    sv.x = (float)rx; sv.y = (float)ry; sv.w = (float)n; sv.h = (float)n;
    sv.view = View3D::look_at(eye, at, 0.0f);
    if (flat_up) {   // straight down: the up vector -z (lbShadow's other case)
      const float e2[3] = {at[0], at[1] + len, at[2]};
      sv.view = View3D::look_at(e2, at, 0.0f);
    }
    sv.ortho = true;
    sv.left = -e; sv.right = e; sv.bottom = -e; sv.top = e;
    sv.near_z = 0.001f; sv.far_z = 5000.0f;
    c.rect((float)rx, (float)ry, (float)(rx + n), (float)(ry + n), Color(255, 255, 255));
    p.model->draw_shadow(c, sv, grey);   // at low detail
    preview_effects_.draw_platform_silhouette(c, sv, p.port, grey);   // its platform, entering or respawning
    // The scissor's two pixels at each edge stay white (the picture clamps to its edge).
    const Color white(255, 255, 255);
    c.rect((float)rx, (float)ry, (float)(rx + n), (float)(ry + 2), white);
    c.rect((float)rx, (float)(ry + n - 4), (float)(rx + n), (float)(ry + n), white);
    c.rect((float)rx, (float)ry, (float)(rx + 2), (float)(ry + n), white);
    c.rect((float)(rx + n - 4), (float)ry, (float)(rx + n), (float)(ry + n), white);
    c.copy_picture(rx, ry, n, n, shadow_image_[p.port], true);
    Shadow3D sh;
    sh.image = shadow_image_[p.port];
    sh.from[0] = f->x; sh.from[1] = f->y;
    // MTXLightOrtho(top e, bottom -e, left -e, right e, 0.45, -0.45, 0.5, 0.5) times the light's view.
    Mtx34 prj;
    for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) prj.m[r][k] = 0.0f;
    prj.m[0][0] = 0.45f / e; prj.m[0][3] = 0.5f;
    prj.m[1][1] = -0.45f / e; prj.m[1][3] = 0.5f;
    prj.m[2][3] = 1.0f;
    sh.project = prj * sv.view;
    out.push_back(sh);
  }
}

void Menu::draw_magnifiers(Canvas& c, const View3D& view, const MatchCamera::View& cv, int32_t frame,
                           const std::vector<const PreviewFighter*>& shown, float x0, float y0) const {
  const replay::Frames& fr = preview_frames_;
  bool on[4] = {false, false, false, false};
  int side[4] = {0, 0, 0, 0};   // (for the warning's sound)
  const StageCamera& sc = preview_stage_.camera();
  const float L = sc.left + sc.centre[0], R = sc.right + sc.centre[0], T = sc.top + sc.centre[1], B = sc.bottom + sc.centre[1];
  // ifMagnify_803F984C: the colour (of the nine) at each corner, by row and column of the place.
  static const uint8_t kCorner[16][4] = {
      {0, 0, 0, 0}, {0, 1, 0, 1}, {1, 2, 1, 2}, {2, 2, 2, 2}, {0, 0, 3, 3}, {0, 1, 3, 4}, {1, 2, 4, 5}, {2, 2, 5, 5},
      {3, 3, 6, 6}, {3, 4, 6, 7}, {4, 5, 7, 8}, {5, 5, 8, 8}, {6, 6, 6, 6}, {6, 7, 6, 7}, {7, 8, 7, 8}, {8, 8, 8, 8}};
  const Mtx34 cam = View3D::look_at(cv.eye, cv.interest);
  const float tn = std::tan(cv.fov * 0.5f * 3.14159265f / 180.0f);
  for (const PreviewFighter* pf : shown) {
    const PreviewFighter& p = *pf;
    if (p.follower || p.port < 0 || p.port >= 4) continue;
    const replay::FighterFrame* f = fr.at(p.port, 0, frame);
    if (!f || f->action <= 0x0D) continue;   // (nor coming back on the platform: the game's x221E_b2, ftLib_80086ED0)
    float at[3];
    if (!p.model->camera_bone_pos(at)) continue;   // the camera subject's bone_pos
    side[p.port] = EffectWorld::side_of(cv, at);
    float q[3];
    cam.apply(at, q);
    bool off = true;
    int sx = 0, sy = 0;
    if (q[2] < -0.001f) {
      const float x = 320.0f + q[0] / (-q[2] * tn * MatchCamera::kAspect) * 320.0f;
      const float y = 240.0f - q[1] / (-q[2] * tn) * 240.0f;
      if (std::fabs(x) < 100000.0f && std::fabs(y) < 100000.0f) {
        sx = (int)x; sy = (int)y;
        off = sx < 0 || sx >= 640 || sy < 0 || sy >= 480;
      }
    }
    // Off as drawn the frame before (playing on); just found, after a jump.
    MagnifyPrev& prev = magnify_prev_[p.port];
    if (prev.frame != frame) {
      prev.before = prev.frame == frame - 1 ? prev.off : off;
      prev.frame = frame;
      prev.off = off;
    }
    off = prev.before;
    const Texture* image = preview_hud_.magnify_image(p.port);
    if (!off || !image) continue;
    // The picture's background: where the point is about the camera's limits.
    auto column = [&](float x) { return x < L ? 0 : x > R ? 3 : x < 0.5f * (L + R) ? 1 : 2; };
    auto row = [&](float y) { return y > T ? 0 : y < B ? 3 : !(y > 0.5f * (T + B)) ? 2 : 1; };
    const int xi = column(at[0]), yi = row(at[1]);
    float fx = 1.0f, fy = 1.0f;
    if (xi == 1) fx = (at[0] - L) / (0.5f * (L + R) - L);
    else if (xi == 2) fx = (at[0] - 0.5f * (L + R)) / (R - 0.5f * (L + R));
    if (yi == 1) fy = (T - at[1]) / (T - 0.5f * (T + B));
    else if (yi == 2) fy = (0.5f * (T + B) - at[1]) / (0.5f * (T + B) - B);
    const uint8_t* corner = kCorner[yi * 4 + xi];
    const float wgt[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    int rgb[3];
    for (int k = 0; k < 3; ++k) {
      float v = 0;
      for (int i = 0; i < 4; ++i) v += wgt[i] * (float)sc.magnify[corner[i]][k];
      rgb[k] = std::clamp((int)v, 0, 255);
    }
    const int rx = (int)x0 & ~1, ry = (int)y0 & ~1;
    c.rect((float)rx, (float)ry, (float)rx + 64, (float)ry + 64, Color((uint8_t)rgb[0], (uint8_t)rgb[1], (uint8_t)rgb[2]));
    float box[6] = {0, 0, 0, 0, 0, 12.5f};
    p.model->camera_box(box);
    const float e = 6.4f * box[5] * 0.125f;
    View3D bv;
    bv.x = (float)rx; bv.y = (float)ry; bv.w = 64; bv.h = 64;
    const float eye[3] = {at[0], at[1], 300.0f};
    bv.view = View3D::look_at(eye, at);
    bv.ortho = true;
    bv.left = -e; bv.right = e; bv.bottom = -e; bv.top = e;
    bv.near_z = 0.1f; bv.far_z = 32768.0f;
    bv.lights = view.lights;
    p.model->draw(c, bv);
    c.copy_picture(rx, ry, 64, 64, *image, true);
    preview_hud_.set_magnify(p.port, true, sx, sy);
    on[p.port] = true;
  }
  for (int port = 0; port < 4; ++port) {
    if (!on[port]) preview_hud_.set_magnify(port, false, 0, 0);
    preview_effects_.set_off_side(port, side[port]);
  }
}

// The P1-P4 tags over the fighters, where the game has them this frame (tag_times.h).
void Menu::place_tags(int32_t frame) const {
  const replay::Frames& fr = preview_frames_;
  for (int port = 0; port < 4; ++port) {
    float x = 0, y = 0;
    bool on = false;
    const replay::FighterFrame* f = fr.at(port, 0, frame);
    if (f && preview_hud_.tag_up(port, frame))
      for (const PreviewFighter& p : preview_fighters_)
        if (p.port == port && !p.follower && p.kind == f->character) { on = tag_place(fr, port, frame, p.model->name_tag_height(), preview_cam_.top(), preview_views_, x, y); break; }
    preview_hud_.set_tag(port, on, x, y);
  }
}

// The replay page's music and sound: what plays, and the sounds of the frames the effects were just stepped through.
void Menu::hear_preview(int32_t frame) const {
  if (!env_.heard || live_ || page_ != replay_page_) return;
  const replay::Frames& fr = preview_frames_;
  const replay::Summary& r = stats_.summary;
  const int32_t last = fr.first + (int32_t)preview_views_.size() - 1, before = heard_frame_;
  const bool timeline = replay_tab_ == 3;   // (on the other tabs the match goes round and round)
  heard_frame_ = frame;
  ReplayHeard now;
  now.match = preview_path_;
  now.stage = r.stage;
  now.ground = preview_stage_.id();
  for (const auto& p : r.players) if (p.present) now.characters.push_back(p.character);
  now.ended = timeline && frame >= last;
  now.playing = !now.ended && (!timeline || timeline_playing_);
  now.jumped = before == INT32_MIN || frame < before || frame - before > 8;
  now.restarted = now.jumped && frame - fr.first < 60;
  if (!now.jumped && (!timeline || timeline_speed_ <= 3)) now.sounds = &preview_effects_.sounds();
  env_.heard(now);
}

void Menu::draw_preview_match(Canvas& c, float x0, float y0, float w, float h, const float* clip) const {
  const replay::Frames& fr = preview_frames_;
  const int32_t count = (int32_t)preview_views_.size();
  if (count <= 0) return;
  const int32_t frame = preview_frame();
  preview_shown_ = true;
  const MatchCamera::View& cv = preview_views_[(size_t)(frame - fr.first)];
  View3D view;
  view.x = x0; view.y = y0; view.w = w; view.h = h;
  view.view = View3D::look_at(cv.eye, cv.interest);
  view.fov_y = cv.fov;
  view.aspect = MatchCamera::kAspect;   // the game's projection, shown on a 4:3 picture as the game is
  view.near_z = 1.0f;
  view.far_z = 16384.0f;
  if (!preview_stage_.lights().empty()) view.lights = &preview_stage_.lights();
  view.fog = preview_stage_.fog();
  // The effects stepped to this frame first (stepping poses the fighters at the frames it runs),
  // then the fighters posed for it (once: their capes and tails swing a step each time).
  std::vector<const PreviewFighter*> shown;
  std::vector<Shadow3D> shadows;
  const bool prepared = prepared_frame_ == frame;
  // The shadows' and magnifiers' pictures are drawn in a corner that is shown (cleared after).
  const float cx = clip ? clip[0] : x0, cy = clip ? clip[1] : y0, cw = clip ? clip[2] - clip[0] : w, ch = clip ? clip[3] - clip[1] : h;
  if (prepared) {
    shown = prepared_shown_;
    shadows = prepared_shadows_;
  } else {
    pose_preview(frame, shown);
    preview_stage_.update((float)(frame - fr.first));
    // The shadows' pictures in the preview's corner, when they fit there (cleared again after).
    if (cw >= (float)kShadowSize && ch >= (float)kShadowSize) draw_shadows(c, frame, shown, (int)std::ceil(cx) & ~1, (int)std::ceil(cy) & ~1, shadows);
  }
  prepared_frame_ = INT32_MIN;
  hear_preview(frame);
  // The fighters and the items under the fighters' lights (the stage file's map_plit), the stage
  // under its own (both at this frame: StageModel::update above or in prepare_preview).
  View3D fighters_view = view;
  if (!preview_stage_.fighter_lights().empty()) fighters_view.lights = &preview_stage_.fighter_lights();
  if (!shadows.empty()) view.shadows = &shadows;
  // The magnifying glass's pictures first, in a corner of the picture cleared again after.
  draw_magnifiers(c, fighters_view, cv, frame, shown, cx, cy);
  // Fountain of Dreams' reflection in its pool (grIzumi_801CCEA0): the match seen from the main
  // camera mirrored in y = 0, drawn in the same corner and copied for the pool. The fighters at low
  // detail under their lights, the effects without fog.
  if (preview_stage_.has_reflection() && cw >= (float)StageModel::kReflectionW && ch >= (float)StageModel::kReflectionH)
    preview_stage_.draw_reflection(c, view, cv.eye, cv.interest, (int)std::ceil(cx) & ~1, (int)std::ceil(cy) & ~1, [&](const View3D& sv) {
      View3D rv = sv;
      rv.lights = fighters_view.lights;
      for (const PreviewFighter* p : shown) p->model->draw_low(c, rv);
      rv.fog = nullptr;
      preview_effects_.draw(c, rv);
    });
  if (clip) c.set_clip(clip[0], clip[1], clip[2], clip[3]);
  // Behind the stage: the fog's colour (Ground_801C1E94), black without one.
  if (const Fog3D* fog = view.fog) c.rect(x0, y0, x0 + w, y0 + h, Color(fog->color[0], fog->color[1], fog->color[2]));
  // In the match camera's order (fn_800301D0): the fighters and items between the stage's solid parts
  // and its see-through ones, their own see-through parts after those, then the effects.
  preview_stage_.draw(c, view, StageModel::When::BeforeFighters);
  // (Mr. Game & Watch and his items first, whole: Camera_80031060.)
  fighters_view.passes = View3D::kEveryPass;
  for (const PreviewFighter* p : shown) if (p->model->outlined()) p->model->draw(c, fighters_view);
  preview_effects_.draw_outlined_items(c, fighters_view);
  fighters_view.passes = View3D::kSolid | View3D::kCutOut;
  for (const PreviewFighter* p : shown) if (!p->model->outlined()) p->model->draw(c, fighters_view);
  preview_effects_.draw_solid(c, fighters_view);
  if (clip_poles_) clip_poles(c, view, frame);
  preview_stage_.draw(c, view, StageModel::When::AfterFighters);
  fighters_view.passes = View3D::kClear;
  for (const PreviewFighter* p : shown) if (!p->model->outlined()) p->model->draw(c, fighters_view);
  preview_effects_.draw_rest(c, fighters_view);
  preview_stage_.draw(c, view, StageModel::When::Front);
  // Pokemon Stadium's screen showing the match (grStadium_801D2FD0 / 801D3084): this picture,
  // copied for the next frame's screen.
  if (StadiumScreen* screen = preview_stage_.screen()) {
    float sx = 0, sy = 0, sw = 0, sh = 0;
    Texture into;
    if (screen->copy_request(sx, sy, sw, sh, into)) {
      const float kx = w / 640.0f, ky = h / 480.0f;
      const int cx = (int)(x0 + sx * kx) & ~1, cy = (int)(y0 + sy * ky) & ~1;
      const int cw = std::max(2, (int)(sw * kx) & ~1), ch = std::max(2, (int)(sh * ky) & ~1);
      c.copy_picture(cx, cy, cw, ch, into);
      screen->copied(cw, ch);
    }
  }
  // The picture's flash (lb_0219.c: a hard hit's), over the match but under the HUD.
  uint8_t flash[4];
  if (preview_effects_.flash(flash)) c.rect(x0, y0, x0 + w, y0 + h, Color(flash[0], flash[1], flash[2], flash[3]));
  if (clip_only_) { if (clip) c.clear_clip(); return; }
  // The tags, by their own camera; then the HUD last (its camera's GX links come after the match's), the lost stocks'
  // bursts under it: not on the screen's copy.
  place_tags(frame);
  preview_hud_.draw_tags(c, x0, y0, w, h);
  preview_effects_.draw_hud(c, preview_hud_.view(x0, y0, w, h));
  preview_hud_.draw(c, x0, y0, w, h, frame);
  if (clip) c.clear_clip();
}

void Menu::load_portraits(Canvas& c) const {
  const replay::Summary& r = stats_.summary;
  const std::vector<int> v = sides(r);
  portraits_dirty_ = false;
  if (portraits_marked_) c.memory_release(portraits_mark_);
  load_timeline_art(c);   // (kept: before the mark)
  portraits_mark_ = c.memory_mark();
  portraits_marked_ = true;
  FighterFiles files;
  files.disc_file = env_.disc_file;
  files.dol_read = env_.dol_read;
  if (!versus_.loaded()) versus_.load(files);
  portrait_tweaks_ = parse_portraits_ini(env_.portraits_ini ? env_.portraits_ini() : std::string());
  portraits_since_ = time_;
  for (auto& b : portrait_box_) { b[0] = 1; b[3] = 0; }
  for (size_t k = 0; k < 2; ++k) {
    portraits_[k].reset();
    partners_[k].reset();
    portrait_character_[k] = -1;
    if (k >= v.size()) continue;
    const replay::PlayerSummary& pl = r.players[v[k]];
    portrait_character_[k] = pl.character;
    auto f = std::make_unique<FighterModel>();
    if (f->load(c, files, pl.character, pl.color)) portraits_[k] = std::move(f);
    if (pl.character == 14) {   // the Ice Climbers: Nana too, in the costume that goes with Popo's
      auto n = std::make_unique<FighterModel>();
      if (n->load(c, files, FighterModel::kNana, pl.color)) partners_[k] = std::move(n);
    }
  }
}

void Menu::draw_replay(Canvas& c) const {
  const replay::Summary& r = stats_.summary;
  const StageName* st = stage_of(r.stage);
  static const char* const kTabNames[] = {"Overview", "Technique", "Inputs", "Timeline"};
  const std::vector<int> v = sides(r);
  // The game in the middle, the players either side (their port's colour, the winner crowned).
  // The match as large as the page allows: 4:3 between the two fighters' panels.
  // The fighters, loaded once for this replay.
  if (portraits_dirty_ && env_.disc_file) {
    load_portraits(c);
    load_preview(c, r);
  }
  const std::string length = replay::clock(r.last_frame - replay::kFirstFrame);
  // The page's colour: the tab's, faded to over 15 frames when the tab changes (Melee's frame fade).
  const Color tc = tab_now_;
  // 3D (the match, the fighters) is drawn on the picture as it stands: through this page's transform
  // (the page growing out of the list's preview window) by hand, with the 2D transform off meanwhile.
  const Xform2D page_x = c.transform();
  auto in_3d = [&](float x0, float y0, float x1, float y1, const std::function<void(float, float, float, float)>& draw3d) {
    float ax, ay, bx, by;
    page_x.apply(x0, y0, ax, ay);
    page_x.apply(x1, y1, bx, by);
    c.set_transform(Xform2D());
    draw3d(ax, ay, bx, by);
    c.set_transform(page_x);
  };
  // Y on the Timeline tab: the match grows out of its window over everything, the page dark behind it.
  const float big = timeline_big();
  const auto over_page = [&] {
    if (big < 1) c.rect(0, 0, 640, 480, Color(0, 0, 0).alpha(big));
    const float a = 162 * (1 - big), b = 64 * (1 - big), x1 = 478 + 162 * big, y1 = 301 + 179 * big;
    c.clear_depth();
    c.rect(a, b, x1, y1, Color(0, 0, 0));
    in_3d(a, b, x1, y1, [&](float x0, float y0, float x1_, float y1_) { draw_preview_match(c, x0, y0, x1_ - x0, y1_ - y0); });
    if (big < 1) frame_box(c, a - 2, b - 2, x1 + 2, y1 + 2, 6.0f, 4.0f, tc.alpha(1 - big), Color(0, 0, 0, 0), 10.0f * (1 - big));
    draw_timeline_page(c);
  };
  if (big >= 1) { over_page(); return; }
  auto slant = [&](float x0, float y0, float x1, float y1, float lean, Color col) {   // a bar leaning right, Melee's tab
    const Vertex2D bar[4] = {{x0 + lean, y0, 0, 0, col}, {x1, y0, 0, 0, col}, {x1 - lean, y1, 0, 0, col}, {x0, y1, 0, 0, col}};
    c.quad(bar, nullptr, Blend::Solid);
  };
  // Along the top: where it came from, the matchup, and the stage, length and date on a striped bar.
  {
    std::string matchup;
    for (size_t k = 0; k < v.size() && k < 2; ++k) matchup += (k ? " vs " : "") + character_name(r.players[v[k]].character, false);
    if (matchup.empty()) matchup = "Replay";
    striped_tab(c, 316, 30, 622, 56, tc);
    text(c, 22, 8, 13.0f, kLabel.alpha(0.75f), "Replays >", 0.15f);
    float px = 26.0f;
    while (px > 14.0f && text_width(matchup, px) > 290) px -= 0.5f;
    text(c, 22, 26 + (26.0f - px) * 0.5f, px, kWhite, matchup, 0.18f);
    std::string info = std::string(st ? st->name : "Replay") + "   " + length;
    const std::string when = short_date(r.start_at);
    if (!when.empty()) info += "   " + when;
    const bool message = !replay_message_.empty() && time_ - replay_message_time_ < 5.0;
    const std::string& right = message ? replay_message_ : info;
    float ip = 14.0f;
    while (ip > 9.0f && text_width(right, ip) > 230) ip -= 0.5f;
    text(c, 614 - text_width(right, ip), 36 + (14.0f - ip) * 0.5f, ip, message ? kValue : kWhite, right, 0.12f);
  }
  // The match in the middle, 4:3, framed in the page's colour.
  const float gx0 = 162, gy0 = 64, gw = 316, gh = 237;
  c.rect(gx0, gy0, gx0 + gw, gy0 + gh, Color(0, 0, 0));
  if (env_.live && !live_) {
    c.image(Canvas::game_picture(), gx0, gy0, gx0 + gw, gy0 + gh, 0, 0, 1, 1, Color(), Blend::Modulate);
  } else if (big > 0) {   // (over_page draws it)
  } else if (preview_ok_) {
    in_3d(gx0, gy0, gx0 + gw, gy0 + gh, [&](float x0, float y0, float x1, float y1) { draw_preview_match(c, x0, y0, x1 - x0, y1 - y0); });
  } else {
    // No match to show (a stage it cannot draw, a file it cannot read): the stage's colour and name.
    const Color sc = st ? st->color : Color(60, 60, 80);
    c.gradient(gx0, gy0, gx0 + gw, gy0 + gh, sc.alpha(0.9f), Color(8, 8, 24));
    const std::string name = st ? st->name : "Replay";
    float px = 24.0f;
    while (px > 10.0f && text_width(name, px) > gw - 12) px -= 1.0f;
    text(c, gx0 + gw * 0.5f - text_width(name, px) * 0.5f, gy0 + gh * 0.5f - px * 0.5f, px, kWhite, name, 0.1f);
  }
  frame_box(c, gx0 - 2, gy0 - 2, gx0 + gw + 2, gy0 + gh + 2, 6.0f, 4.0f, tc, Color(0, 0, 0, 0), 10.0f);
  // A panel each side: the player's port colour, the fighter, who it is, stocks and percent; the
  // winner's edged in gold under a WINNER ribbon.
  auto panel = [&](size_t k, float x0, float x1) {
    if (k >= v.size()) return;
    const replay::PlayerSummary& pl = r.players[v[k]];
    const Color pc = kPortColor[pl.port & 3];
    const bool won = v[k] == r.winner;
    const float y0 = gy0 - 4, y1 = gy0 + gh + 4;
    fill(c, rounded(x0, y0, x1, y1, 8.0f), pc.alpha(0.6f), Color(8, 6, 26, 220), y0, y1);
    in_3d(x0, y0 + 3, x1, y1, [&](float a, float b, float cc, float d) { draw_portrait(c, k, a, b, cc, d); });
    frame_box(c, x0, y0, x1, y1, 8.0f, 3.0f, won ? kCursor : pc.alpha(0.9f), Color(0, 0, 0, 0), won ? 10.0f : 0.0f);
    c.gradient(x0 + 3, y1 - 70, x1 - 3, y1 - 3, Color(0, 0, 0, 0), Color(0, 0, 20, 210));
    const std::string name = character_name(pl.character, false);
    float px = 20.0f;
    while (px > 10.0f && text_width(name, px) > x1 - x0 - 14) px -= 1.0f;
    text(c, x0 + 7, y1 - 64, px, kWhite, name, 0.2f);
    std::string tag = pl.name.empty() ? "P" + std::to_string(pl.port + 1) : pl.name;
    if (!pl.code.empty()) tag += " " + pl.code;
    if (pl.port >= 0 && pl.port < 4 && (r.phillip_ports & (1 << pl.port))) tag += " (Phillip)";
    float tp = 11.0f;
    while (tp > 8.0f && text_width(tag, tp) > x1 - x0 - 14) tp -= 0.5f;
    text(c, x0 + 7, y1 - 41, tp, kLabel, tag, 0.0f);
    for (int s2 = 0; s2 < std::max(0, pl.end_stocks) && s2 < 8; ++s2) c.rect(x0 + 8 + s2 * 12.0f, y1 - 22, x0 + 17 + s2 * 12.0f, y1 - 13, pc);
    const std::string pct = pl.end_stocks > 0 ? number(pl.end_percent, 0) + "%" : "";
    if (!pct.empty()) text(c, x1 - 8 - text_width(pct, 15.0f), y1 - 25, 15.0f, kValue, pct, 0.1f);
    if (won) {
      slant(x0, y0 + 8, x1, y0 + 28, -10, kCursor);
      text(c, x0 + 8, y0 + 11, 13.0f, Color(40, 25, 0), "WINNER", 0.15f, false);
    }
  };
  panel(0, 18, 156);
  panel(1, 484, 622);
  // The statistics below, the tabs in the box's top edge (L and R, or left and right).
  const float top = 310, bx0 = 18, bx1 = 622, by1 = 472;
  frame_box(c, bx0, top, bx1, by1, 12.0f, 3.0f, tc, Color(6, 4, 20, 205), 10.0f);
  {
    float x = bx0 + 12;
    for (int t = 0; t < 4; ++t) {
      const float tp = 12.0f, w = text_width(kTabNames[t], tp) + 24;
      const bool on = t == replay_tab_;
      slant(x, top + 6, x + w, top + 26, 8, on ? kCursor : kTabColors[t].alpha(0.35f));
      text(c, x + 12, top + 10, tp, on ? Color(30, 20, 0) : kLabel, kTabNames[t], 0.15f, false);
      x += w + 4;
    }
    const char* hint = timeline_can_fill() ? "Y  Full screen     B  Back" : "Y  Replay player     B  Back";
    text(c, bx1 - 12 - text_width(hint, 11.0f), top + 11, 11.0f, Color(200, 200, 220, 200), hint, 0.0f, false);
  }
  auto stat_of = [&](size_t k) -> const replay::PlayerStats* {
    if (k >= v.size()) return nullptr;
    for (const auto& ps : stats_.players) if (ps.port == v[k]) return &ps;
    return nullptr;
  };
  if (replay_tab_ < 3) {
    struct Row { const char* label; std::function<std::string(const replay::PlayerStats&)> value; };
    std::vector<Row> rows;
    if (replay_tab_ == 0) {
      rows = {{"Kills", [](const replay::PlayerStats& s) { return std::to_string(s.kills); }},
              {"Damage done", [](const replay::PlayerStats& s) { return number(s.damage_done, 1) + "%"; }},
              {"Openings / kill", [](const replay::PlayerStats& s) { return s.kills ? number(s.openings_per_kill(), 1) : std::string("-"); }},
              {"Damage / opening", [](const replay::PlayerStats& s) { return s.openings ? number(s.damage_per_opening(), 1) : std::string("-"); }},
              {"Neutral wins", [](const replay::PlayerStats& s) { return std::to_string(s.neutral_wins); }},
              {"Counter hits", [](const replay::PlayerStats& s) { return std::to_string(s.counter_hits); }},
              {"Beneficial trades", [](const replay::PlayerStats& s) { return std::to_string(s.beneficial_trades) + " / " + std::to_string(s.trades); }},
              {"Self-destructs", [](const replay::PlayerStats& s) { return std::to_string(s.self_destructs); }}};
    } else if (replay_tab_ == 1) {
      rows = {{"L-cancels", [](const replay::PlayerStats& s) {
                 const int n = s.l_cancels + s.l_cancel_misses;
                 return n ? std::to_string(s.l_cancels) + " / " + std::to_string(n) + "  (" + number(100.0 * s.l_cancels / n, 0) + "%)" : std::string("-"); }},
              {"Wavedashes", [](const replay::PlayerStats& s) { return std::to_string(s.wavedashes); }},
              {"Wavelands", [](const replay::PlayerStats& s) { return std::to_string(s.wavelands); }},
              {"Dash dances", [](const replay::PlayerStats& s) { return std::to_string(s.dash_dances); }},
              {"Rolls", [](const replay::PlayerStats& s) { return std::to_string(s.rolls); }},
              {"Spot dodges", [](const replay::PlayerStats& s) { return std::to_string(s.spot_dodges); }},
              {"Air dodges", [](const replay::PlayerStats& s) { return std::to_string(s.air_dodges); }},
              {"Ledge grabs", [](const replay::PlayerStats& s) { return std::to_string(s.ledge_grabs); }}};
    } else {
      rows = {{"Inputs / minute", [](const replay::PlayerStats& s) { return number(s.inputs_per_minute, 1); }},
              {"Digital / minute", [](const replay::PlayerStats& s) { return number(s.digital_per_minute, 1); }},
              {"Inputs", [](const replay::PlayerStats& s) { return std::to_string(s.inputs); }},
              {"Digital inputs", [](const replay::PlayerStats& s) { return std::to_string(s.digital_inputs); }},
              {"Peak percent", [](const replay::PlayerStats& s) { return number(s.peak_percent, 0) + "%"; }},
              {"Damage taken", [](const replay::PlayerStats& s) { return number(s.damage_taken, 1) + "%"; }},
              {"Openings", [](const replay::PlayerStats& s) { return std::to_string(s.openings); }},
              {"Successful", [](const replay::PlayerStats& s) { return std::to_string(s.successful); }}};
    }
    const replay::PlayerStats* a = stat_of(0);
    const replay::PlayerStats* b = stat_of(1);
    const Color ca = v.size() > 0 ? mix(kPortColor[r.players[v[0]].port & 3], kWhite, 0.45f) : kValue;
    const Color cb = v.size() > 1 ? mix(kPortColor[r.players[v[1]].port & 3], kWhite, 0.45f) : kValue;
    for (size_t i = 0; i < rows.size(); ++i) {
      const float y = top + 36 + (float)i * 15.6f, px = 13.0f;
      if (i % 2) c.rect(bx0 + 6, y - 2, bx1 - 6, y + 13.6f, Color(255, 255, 255, 12));
      text(c, 320 - text_width(rows[i].label, px) * 0.5f, y, px, kLabel, rows[i].label, 0.1f);
      if (a) { const std::string t = rows[i].value(*a); text(c, 170 - text_width(t, px + 1) * 0.5f, y, px + 1, ca, t, 0.1f); }
      if (b) { const std::string t = rows[i].value(*b); text(c, 470 - text_width(t, px + 1) * 0.5f, y, px + 1, cb, t, 0.1f); }
    }
    if (!a && !b) text(c, 40, top + 44, 15.0f, kLabel, replay_message_.empty() ? std::string("No statistics.") : replay_message_, 0.0f);
  } else if (big <= 0) {
    draw_timeline_page(c);
  }
  if (big > 0) over_page();
}

// The results screen's Timeline tab: a lane for each player (their combos and the stocks they took; close up, what they are doing), the
// percents between the lanes, the clip marks, the part cut out, and what is under the cursor in words.
// The results screen's last tab (highlights.cpp).
void Menu::results_page_draw(Canvas& c, const Texture& page, float alpha) const {
  if (alpha <= 0) return;
  if (page) c.image(page, 150, 66, 490, 321, 0, 0, 1, 1, Color().alpha(alpha));
  lean_ = 0;
  auto middle = [&](float y, float px, Color col, const std::string& s) { text(c, 320 - text_width(s, px) * 0.5f, y, px, col.alpha(alpha), s, 0); };
  std::string who;
  int players = 0;
  for (const replay::PlayerSummary& p : stats_.summary.players) {
    if (!p.present) continue;
    who += (players++ ? " vs " : "") + std::string(character_name(p.character, false));
  }
  middle(352, 18, Color(), players > 2 ? std::to_string(players) + " players" : who);
  middle(376, 13, Color(180, 180, 195), "All its statistics, the timeline, and your other replays");
  const std::string open = "Open the replay manager";
  const float w = text_width(open, 15) + 21, x = 320 - w * 0.5f;
  c.rect(x - 12, 396, x + w + 12, 420, Color(255, 204, 51).alpha(alpha));
  const Color green = Color(40, 170, 120).alpha(alpha);
  fill(c, rounded(x, 400.5f, x + 15, 415.5f, 7.5f), green, green, 400.5f, 415.5f);
  text(c, x + 7.5f - text_width("A", 12) * 0.5f, 401.4f, 12, kWhite.alpha(alpha), "A", 0, false);
  text(c, x + 21, 400, 15, Color(50, 32, 0).alpha(alpha), open, 0, false);
  results_message(c, 424, alpha);
  lean_ = 1;
}

// What to do with the part.
void Menu::draw_use_window(Canvas& c) const {
  if (!use_) return;
  const std::vector<int> v = sides(stats_.summary);
  auto name_of = [&](int port) { return character_name(stats_.summary.players[port & 3].character, false); };
  const float k = smooth((float)((time_ - use_since_) * 60.0 / 9.0));
  const Xform2D page = timeline_results_ ? Xform2D() : c.transform();
  c.set_transform(page);
  c.rect(0, 0, 640, 480, Color(0, 0, 0).alpha(0.45f * k));
  Xform2D grow = page;
  {
    // Out of its middle (320, 205), over the page's own transform.
    float ox, oy, ax, ay, bx, by;
    page.apply(320, 205, ox, oy); page.apply(321, 205, ax, ay); page.apply(320, 206, bx, by);
    grow.a = (ax - ox) * k; grow.b = (ay - oy) * k; grow.c = (bx - ox) * k; grow.d = (by - oy) * k;
    grow.tx = ox - grow.a * 320 - grow.c * 205; grow.ty = oy - grow.b * 320 - grow.d * 205;
  }
  c.set_transform(grow);
  const float wx0 = 150, wx1 = 490, wy0 = 118, wy1 = 292;
  if (timeline_results_ && timeline_card_) {   // the player cards' own frame: its corners kept, its middles stretched
    const float y0 = wy0 - 5, y1 = wy1 + 11, cw = 33, xs[4] = {wx0, wx0 + cw, wx1 - cw, wx1}, us[4] = {0, 1, 1, 0};
    const Color edge(230, 230, 245);
    c.rect(wx0 + 4, y0 + 4, wx1 - 4, y1 - 6, Color(5, 5, 15, 247));
    for (int i = 0; i < 3; ++i) {
      c.image(timeline_card_, xs[i], y0, xs[i + 1], y0 + 14.5f, us[i], 0, us[i + 1], 0.469f, edge);
      c.image(timeline_card_, xs[i], y0 + 14.5f, xs[i + 1], y1 - 17.3f, us[i], 0.469f, us[i + 1], 0.5f, edge);
      c.image(timeline_card_, xs[i], y1 - 17.3f, xs[i + 1], y1, us[i], 0.5f, us[i + 1], 1, edge);
    }
  } else {
    frame_box(c, wx0, wy0, wx1, wy1, 12, 3, kTabColors[3], Color(6, 4, 20, 245), 10);
  }
  text(c, wx0 + 16, wy0 + 9, 18, kWhite, "Use this part", 0.18f);
  const std::string len = number((double)(cut_at_[1] - cut_at_[0]) / 60.0, 1) + " seconds";
  text(c, wx1 - 16 - text_width(len, 13), wy0 + 12, 13, kValue, len, 0.1f);
  static const char* const rows[5] = {"You play", "Opponent", "Practice in Training CE", "Save to the Lab", "Save as a clip"};
  const bool lab = lab_refusal().empty();
  for (int i = 0; i < 5; ++i) {
    const float ty = wy0 + 37 + (float)i * 25 + (i > 1 ? 6 : 0);
    const bool on = i == use_row_, off = (!lab && i < 4) || (i == 2 && !practice_refusal_.empty());
    if (on) fill(c, rounded(wx0 + 9, ty - 2, wx1 - 9, ty + 19, 8), kCursor.alpha(off ? 0.55f : 1.0f), kCursor.alpha(off ? 0.55f : 1.0f), ty - 2, ty + 19);
    const Color ink = on ? Color(50, 32, 0) : off ? Color(120, 120, 145) : kWhite;
    text(c, wx0 + 20, ty + 1, 15, ink, rows[i], 0.1f, !on);
    if (i > 1 || v.empty()) continue;
    const std::string value = i == 0 ? name_of(v[(size_t)std::clamp(use_you_, 0, (int)v.size() - 1)]) : std::string(use_still_ ? "Stands still" : "Repeats the match");
    const float rx = wx1 - 20 - (on ? 14 : 0), lx = rx - text_width(value, 15);
    text(c, lx, ty + 1, 15, on ? ink : off ? ink : kValue, value, 0.1f, !on);
    if (on) {
      const float my = ty + 9;
      tri(c, {lx - 13, my}, {lx - 6, my - 5}, {lx - 6, my + 5}, ink, ink, ink);
      tri(c, {rx + 13, my}, {rx + 6, my - 5}, {rx + 6, my + 5}, ink, ink, ink);
    }
  }
  c.set_transform(page);
}

#include "timeline_draw.inc"

// ---------------------------------------------------------------- Cosmetics (docs/cosmetics-2026-12-22.md)
// The menu's drawing, for cosmetics_ui.cpp (menu_paint.h).
MenuPaint Menu::menu_paint() const {
  MenuPaint p;
  p.text = [this](Canvas& c, float x, float y, float px, Color col, const std::string& s, float skew, bool shadow) { text(c, x, y, px, col, s, skew, shadow); };
  p.width = [this](const std::string& s, float px) { return text_width(s, px); };
  p.light = light_now_;
  p.panel = kThemes[theme_index()].panel;
  p.time = time_;
  p.flash = flash_;
  return p;
}
namespace paint {
void frame_box(Canvas& c, float x0, float y0, float x1, float y1, float r, float w, Color col, Color inside, float glow) { launcher::frame_box(c, x0, y0, x1, y1, r, w, col, inside, glow); }
void frame_edge(Canvas& c, float x0, float y0, float x1, float y1, float r, float w, Color col) { launcher::frame_edge(c, x0, y0, x1, y1, r, w, col); }
void round_box(Canvas& c, float x0, float y0, float x1, float y1, float r, Color top, Color bottom) { fill(c, rounded(x0, y0, x1, y1, r), top, bottom, y0, y1); }
void striped_tab(Canvas& c, float x0, float y0, float x1, float y1, Color col) { launcher::striped_tab(c, x0, y0, x1, y1, col); }
void arrow(Canvas& c, float x, float cy, float h, bool right, Color col) { launcher::arrow(c, x, cy, h, right, col); }
float gold_plate(Canvas& c, float x0, float x1, float y, float h, float now, float flash) {   // draw_list's, at any size
  const float cy = y + h * 0.5f, cap_x = x1 - h * 0.6f, cap_r = h * 0.36f;
  const std::vector<Pt> plate = {{x0 + 10, y}, {cap_x, y}, {cap_x, y + h}, {x0 + 10, y + h}, {x0, cy}};
  const std::vector<Pt> halo = {{x0 + 8, y - 4}, {cap_x + 6, y - 4}, {cap_x + 6, y + h + 4}, {x0 + 8, y + h + 4}, {x0 - 6, cy}};
  const Color glow(255, 190, 40, (uint8_t)(70 + flash * 80));
  fill(c, halo, glow, glow, y, y + h, Blend::Glow);
  fill(c, plate, Color(255, 226, 122), Color(224, 164, 0), y, y + h);
  for (size_t j = 0; j < plate.size(); ++j) line(c, plate[j], plate[(j + 1) % plate.size()], 1.5f, Color(203, 152, 50));
  disc(c, cap_x, cy, cap_r, kCursor);
  ring(c, cap_x, cy, cap_r, 2.0f, Color(203, 152, 50));
  ring(c, cap_x, cy, cap_r * 0.4f, 1.6f, Color(58, 38, 0));
  const float pulse = (114.0f + 89.0f * std::cos(2.0f * kPi * (now - 0.1f) / kPulse)) / 255.0f;
  ring(c, cap_x, cy, cap_r + 4, 2.5f, Color(255, 249, 127).alpha(pulse * 0.55f), Blend::Glow);
  return cap_x - cap_r - 6;
}
Color frame_colour(Color light) { return scaled(light, 0.93f); }
}  // namespace paint

namespace {
// The Ice Climbers are two fighters here, each with costumes of its own.
constexpr int kPopo = 14, kCosFighters = 27;
int cos_fighter(int row) { return row <= kPopo ? row : row == kPopo + 1 ? FighterModel::kNana : row - 1; }
int cos_fighter_row(int subject) { return subject <= kPopo ? subject : subject == FighterModel::kNana ? kPopo + 1 : subject + 1; }
std::string cos_name(bool stage, int subject) {
  if (stage) { const StageName* s = stage_of(subject); return s ? s->name : "Stage"; }
  return subject == kPopo ? "Popo" : subject == FighterModel::kNana ? "Nana" : character_name(subject, false);
}
}  // namespace

// The Cosmetics pages' rows, made again whenever one opens or its skins change.
void Menu::build_cosmetics_page(Page& p, int page) {
  namespace store = cosmetics::store;
  cos_built_ = store::generation();
  p.items.clear();
  auto link = [&](std::string label, std::string description, std::function<void()> go, std::function<std::string()> value, int opens = -1) {
    Item i;
    i.link = opens;   // (an Action's: only the arrow on its row)
    i.kind = Item::Action; i.label = std::move(label); i.description = std::move(description); i.value = std::move(value);
    i.act = [go = std::move(go)] { go(); return Outcome::None; };
    p.items.push_back(std::move(i));
  };
  auto many = [](bool stage, int subject) { const int n = store::count(stage, subject); return n ? std::to_string(n) + (n == 1 ? " skin" : " skins") : std::string(); };
  auto open_subject = [this](bool stage, int subject, int from) {
    if (stage != cos_stage_ || subject != cos_subject_) { cos_costume_ = 0; pages_[cos_skins_page_]->cursor = pages_[cos_skins_page_]->scroll = 0; cos_skin_.clear(); }
    cos_stage_ = stage; cos_subject_ = subject;
    pages_[cos_skins_page_]->parent = from;
    enter(cos_skins_page_);
  };
  if (page == cos_page_) {
    link("Fighters", "Make skins for the fighters: their colors, and the colors of what they carry and throw.", [this] { enter(cos_fighters_page_); }, {});
    link("Stages", "Make skins for the stages, a layer at a time. Only you see your stage skins.", [this] { enter(cos_stages_page_); }, {});
    for (Item& i : p.items) { i.kind = Item::Link; i.link = &i == &p.items[0] ? cos_fighters_page_ : cos_stages_page_; }
    if (aud_page_ >= 0) {
      link("Audio", "Add your own music, and hear it. Choosing where each song plays comes next.", [this] { enter(aud_page_); }, {});
      p.items.back().kind = Item::Link; p.items.back().link = aud_page_;
    }
    link("Character select", "The style of the character select, one tab for each.", [this] { enter(cos_select_page_); },
         [this] { return std::string(settings_.css_style == 1 ? "Smash 64" : "Melee"); });
    p.items.back().kind = Item::Link; p.items.back().link = cos_select_page_;
    if (nuc_page_ >= 0) {
      link("SSBM Nucleus", "Costumes, stage skins and effects other players made, from ssbmnucleus.net. Each is checked on this PC before the game opens it.", [this] { open_nucleus(); }, {});
      p.items.back().kind = Item::Link; p.items.back().link = nuc_page_;
    }
  } else if (page == cos_fighters_page_) {
    for (int row = 0; row < kCosFighters; ++row) {
      const int id = cos_fighter(row);
      link(cos_name(false, id), "Make a skin for " + cos_name(false, id) + ", or choose the one to play in.", [open_subject, id, this] { open_subject(false, id, cos_fighters_page_); }, [many, id] { return many(false, id); }, cos_skins_page_);
    }
  } else if (page == cos_stages_page_) {
    for (const StageName& s : kStages)
      link(s.name, std::string("Make a skin for ") + s.name + ", or choose the one to play on.", [open_subject, id = s.id, this] { open_subject(true, id, cos_stages_page_); }, [many, id = s.id] { return many(true, id); }, cos_skins_page_);
  } else if (page == cos_select_page_) {
    const bool n64 = select_tab_ == 1;
    Item use;
    use.kind = Item::Choice; use.label = "Use this style"; use.choices = {"Off", "On"};
    use.description = n64 && settings_.engine != "native" ? "Only the Native engine has this style: on the Recomp, chosen now, the select stays Melee's."
                    : n64 ? "On: the fighters stand in the doors, turning while you point at them. Choose one and it faces you and poses."
                          : "On: Melee's own character select, with its portraits.";
    use.get = [this] { return settings_.css_style == select_tab_ ? 1 : 0; };
    use.set = [this](int k) { settings_.css_style = k ? select_tab_ : 1 - select_tab_; };
    p.items.push_back(std::move(use));
    if (n64) {
      Item when;
      when.kind = Item::Choice; when.label = "When chosen"; when.choices = {"Random", "Victory 1", "Victory 2", "Victory 3", "Select pose"};
      when.get = [this] { return settings_.css_pose; };
      when.set = [this](int k) { settings_.css_pose = k; };
      p.items.push_back(std::move(when));
    }
    if (env_.try_select) {
      link("Try it", "The character select in this style, over the whole screen. Nothing you choose there is kept.", [] {}, {});
      p.items.back().act = [this] { env_.try_select(select_tab_); return Outcome::Play; };
      p.items.back().link = cos_select_page_;                // (only the arrow on its row)
    }
  } else if (page == cos_skins_page_) {
    p.title = cos_name(cos_stage_, cos_subject_);
    if (!cos_stage_) {
      Item i;
      i.kind = Item::Choice; i.label = "Costume";
      i.description = "The costume a skin is made from, and worn on. Some play differently: Captain Falcon's green one is an example.";
      for (int k = 0; k < CosmeticsUi::costumes(cos_subject_); ++k) i.choices.push_back(CosmeticsUi::costume_name(cos_subject_, k));
      i.get = [this] { return cos_costume_; };
      i.set = [this](int k) { cos_costume_ = k; cos_built_ = 0; };   // its skins' rows: the next update (generations start at 1)
      p.items.push_back(std::move(i));
    }
    const std::string used = store::in_use(cos_stage_, cos_subject_, cos_costume_);
    link("Vanilla", cos_stage_ ? "Play on the stage as it is on the disc." : "Play in this costume as it is on the disc.",
         [this] { if (!store::use(cos_stage_, cos_subject_, cos_costume_, "")) cos_note_ = "It could not be saved: is the disk full?"; }, [used] { return used.empty() ? std::string("In use") : std::string(); });
    for (const cosmetics::Skin& s : store::list(cos_stage_, cos_subject_)) {
      if (!cos_stage_ && s.costume != cos_costume_) continue;
      link(s.name, "Use this skin, change its colors, name it, copy it or delete it.", [this, id = s.id] { cos_skin_ = id; pages_[cos_skin_page_]->cursor = 0; enter(cos_skin_page_); },
           [on = store::in_use(cos_stage_, cos_subject_, store::place_of(s)) == s.id, slot = s.slot] {
             return slot ? (on ? "Added " : "Off: added ") + std::to_string(slot) : on ? std::string("In use") : std::string(); }, cos_skin_page_);
      p.items.back().bind_action = -2;                    // a skin's row: `right` is its id
      p.items.back().right = s.id;
      if (s.id == cos_skin_ && &p != pages_[page_].get()) p.cursor = (int)p.items.size() - 1;
    }
    link("New skin", cos_stage_ ? "Start a new skin from the look on the disc." : "Start a skin that is worn in this costume's place.", [this] { edit_cosmetics(true); }, {}, cos_edit_page_);
    if (!cos_stage_) {
      const int slot = store::free_slot(cos_subject_);
      link("New costume", slot && settings_.engine != "native" ? "A costume of its own, after the vanilla ones. Only the Native engine has them: on the Recomp, chosen now, X and Y don't reach it."
                          : slot ? "Start a costume of its own, made from this one: X and Y reach it after the vanilla costumes. Who doesn't have it sees neutral."
                               : "All 16 added costumes are taken: delete one, or have it replace a vanilla one.", [this, slot] { if (slot) edit_cosmetics(true, slot); }, {}, slot ? cos_edit_page_ : -1);
    }
  } else if (page == cos_skin_page_) {
    cosmetics::Skin s;
    const bool there = store::find(cos_skin_, s);
    p.title = there ? s.name : "Skin";
    Item i;
    i.kind = Item::Choice; i.label = "In use"; i.choices = {"Off", "On"};
    i.description = cos_stage_ ? "On: matches on this stage show this skin." : s.slot ? (settings_.engine == "native" ? "On: X and Y reach this costume at the character select." : "Only the Native engine has added costumes: on the Recomp, chosen now, X and Y don't reach it.") : "On: this costume wears the skin in your matches.";
    i.get = [this, place = store::place_of(s)] { return store::in_use(cos_stage_, cos_subject_, place) == cos_skin_ ? 1 : 0; };
    i.set = [this, place = store::place_of(s)](int k) { if (!store::use(cos_stage_, cos_subject_, place, k ? cos_skin_ : "")) cos_note_ = "It could not be saved: is the disk full?"; };
    p.items.push_back(std::move(i));
    if (there && !cos_stage_) {
      std::vector<int> free = {0};                        // the added costumes no other skin of the fighter's takes
      const std::vector<cosmetics::Skin> all = store::list(false, cos_subject_);
      for (int slot = 1; slot <= cosmetics::kSlots; ++slot)
        if (std::none_of(all.begin(), all.end(), [&](const cosmetics::Skin& k) { return k.slot == slot && k.id != s.id; })) free.push_back(slot);
      Item w;
      w.kind = Item::Choice; w.label = "Worn as";
      w.description = "In a vanilla costume's place, or as a costume of its own after them. Who doesn't have an added one sees neutral.";
      if (cos_subject_ == 18 || cos_subject_ == 19 || cos_subject_ == 14 || cos_subject_ == 26)
        w.description = "In a vanilla costume's place, or as one of its own. " + cos_name(false, cos_subject_ == 18 ? 19 : cos_subject_ == 19 ? 18 : cos_subject_ == 14 ? 26 : 14) + "'s with the same number goes with it.";
      for (int slot : free) w.choices.push_back(slot ? "Added " + std::to_string(slot) : CosmeticsUi::costume_name(cos_subject_, s.costume));
      w.get = [free, slot = s.slot] { return (int)(std::find(free.begin(), free.end(), slot) - free.begin()); };
      w.set = [this, free](int k) {
        cosmetics::Skin n;
        if (!store::find(cos_skin_, n)) return;
        n.slot = free[(size_t)k];
        if (!store::save(n)) cos_note_ = "It could not be saved: is the disk full?";
      };
      p.items.push_back(std::move(w));
    }
    link("Edit", "Change its colors, with the model beside them.", [this] { edit_cosmetics(false); }, {}, cos_edit_page_);
    link("Rename", "Give it another name.", [this] { cosmetics::Skin k; if (store::find(cos_skin_, k)) cosmetics_->type_name(k.name); }, {});
    link("Copy", "Make another skin that starts from this one.", [this] {
      cosmetics::Skin k;
      if (!store::find(cos_skin_, k)) return;
      k.id = store::new_id();
      k.name = store::free_name(k.stage, k.subject);
      if (k.slot) k.slot = store::free_slot(k.subject);
      if (!store::save(k)) { cos_note_ = "It could not be saved: is the disk full?"; return; }
      cos_skin_ = k.id;
      enter(cos_skins_page_);
    }, {});
    link("Delete", "Delete this skin from this PC.", [this] {
      confirm_open_ = true;
      confirm_yes_ = false;
      confirm_title_ = "Delete this skin?";
      confirm_text_ = "It cannot be brought back.";
      confirm_action_ = [this] {
        if (!store::remove(cos_skin_)) { cos_note_ = "It could not be deleted."; return; }
        cos_skin_.clear();
        enter(cos_skins_page_);
      };
    }, {});
  }
  for (Item& i : p.items) {   // a note about what went wrong takes the description's place
    const std::string d = i.description;
    if (page == cos_select_page_ && i.label == "When chosen") {
      i.describe = [this] {
        static const char* const what[5] = {"One of the fighter's victory poses from the results screen, of those they stay in place in.", "The first victory pose, or another where the fighter would leave the door in it.",
                                            "The second victory pose, or another where the fighter would leave the door in it.", "The third victory pose, or another where the fighter would leave the door in it.",
                                            "A pose named Selected on the disc, or a victory pose where the fighter would leave the door in it."};
        return std::string(what[std::clamp(settings_.css_pose, 0, 4)]);
      };
      continue;
    }
    i.describe = [this, d] { return cos_note_.empty() ? d : cos_note_; };
  }
  if (p.items.empty()) return;
  p.cursor = std::clamp(p.cursor, 0, (int)p.items.size() - 1);
  p.scroll = std::clamp(p.scroll, std::max(0, p.cursor - visible_rows(p) + 1), p.cursor);
}

void Menu::edit_cosmetics(bool is_new, int slot) {
  cosmetics::Skin s;
  if (is_new) {
    s.id = cosmetics::store::new_id();
    s.name = cosmetics::store::free_name(cos_stage_, cos_subject_);
    s.stage = cos_stage_; s.subject = cos_subject_; s.costume = cos_stage_ ? 0 : cos_costume_;
    s.slot = slot;
  } else if (!cosmetics::store::find(cos_skin_, s)) return;
  cos_new_ = is_new;
  cosmetics_->edit(s, is_new);
  pages_[cos_edit_page_]->parent = page_;
  enter(cos_edit_page_);
}

bool Menu::select_shown(const Page& p) const {
  if (cos_select_page_ < 0) return false;
  return page_ == cos_select_page_ || (page_ == cos_page_ && p.cursor < (int)p.items.size() && p.items[(size_t)p.cursor].link == cos_select_page_);
}

// Character select's rows in the menu's frame: the styles' tabs on L and R, a gold dot on the one in use, then the rows.
void Menu::draw_select_list(Canvas& c, const Page& p) const {
  const Color ink(50, 32, 0), dim(120, 120, 145);
  static const char* const tabs[2] = {"Melee", "Smash 64"};
  frame_box(c, kListX, kListY, kListX + kListW, kListMaxBottom, 14.0f, 5.0f, scaled(light_now_, 0.93f), Color(6, 4, 20, 184));
  text(c, 40, 78, 12.0f, kValue, "L", 0.0f);
  text(c, 340, 78, 12.0f, kValue, "R", 0.0f);
  for (int i = 0; i < 2; ++i) {
    const float x0 = 56 + (float)i * 139, x1 = x0 + 136;
    const bool on = select_tab_ == i;
    paint::round_box(c, x0, 73, x1, 95, 5.0f, on ? Color(60, 70, 150) : Color(24, 26, 48), on ? Color(60, 70, 150) : Color(24, 26, 48));
    text(c, (x0 + x1 - text_width(tabs[i], 15.0f)) * 0.5f, 76, 15.0f, on ? kWhite : dim, tabs[i], 0.2f, on);
    if (settings_.css_style == i) disc(c, x0 + 12, 84, 3.5f, kValue);
  }
  for (int i = 0; i < (int)p.items.size(); ++i) {
    const Item& it = p.items[(size_t)i];
    const float y = 108 + (float)i * 27;
    const bool on = i == p.cursor;
    if (on) paint::gold_plate(c, 34, 354, y - 2, 25, (float)time_, flash_);
    text(c, 54, y, 20.0f, on ? ink : kLabel, it.label, 0.2f, !on);
    const std::string v = it.current();
    if (!v.empty()) {
      const float right = on ? 318.0f : 346.0f, w = text_width(v, 16.0f);
      text(c, right - w, y + 2, 16.0f, on ? ink : kValue, v, 0.0f, !on);
      if (on && it.choices.size() > 2) { text(c, right - w - 14, y + 4, 12.0f, ink, "<", 0.0f, false); text(c, right + 4, y + 4, 12.0f, ink, ">", 0.0f, false); }
    }
    if (it.link >= 0 && !on) text(c, 334, y + 4, 13.0f, kValue, ">", 0.0f);
  }
}

// The model beside the Cosmetics lists: what the cursor is on, in the skin it would play in.
void Menu::draw_cosmetics_window(Canvas& c, const Page& p, float x0, float y0, float x1, float y1) const {
  namespace store = cosmetics::store;
  bool stage = cos_stage_;
  int subject = cos_subject_, costume = cos_stage_ ? 0 : cos_costume_;
  std::string id;
  if (select_shown(p)) {
    cosmetics_->want_nothing();
    const int style = page_ == cos_select_page_ ? select_tab_ : settings_.css_style;
    select_preview_->draw(c, x0, y0, x1, y1 - 18, style, settings_.css_pose, time_);
    const std::string name = style ? "Smash 64 style" : "Melee style";
    text(c, (x0 + x1 - text_width(name, 12.0f)) * 0.5f, y1 - 15, 12.0f, Color(190, 240, 240), name, 0.0f);
    return;
  }
  if (page_ == cos_page_) { stage = p.cursor == 1; subject = stage ? kStages[pages_[cos_stages_page_]->cursor].id : cos_fighter(pages_[cos_fighters_page_]->cursor); costume = 0; }
  if (page_ == cos_fighters_page_) { stage = false; subject = cos_fighter(p.cursor); costume = 0; }
  if (page_ == cos_stages_page_) { stage = true; subject = kStages[p.cursor].id; costume = 0; }
  const Item& item = p.items[(size_t)p.cursor];
  if (page_ == cos_skin_page_) id = cos_skin_;
  else if (page_ == cos_skins_page_ && item.bind_action == -2) id = item.right;
  else if (page_ != cos_skins_page_ || item.kind == Item::Choice) id = store::in_use(stage, subject, costume);
  cosmetics::Skin s;
  const bool have = !id.empty() && store::find(id, s);
  cosmetics_->want(stage, subject, costume, have ? &s : nullptr);
  cosmetics_->draw_window(c, menu_paint(), x0, y0, x1, y1);
}

// A skin's editor: the page's title bar as the lists have it, then the editor itself.
void Menu::draw_cosmetics_edit(Canvas& c) const {
  const cosmetics::Skin& s = cosmetics_->skin();
  striped_tab(c, std::max(kListX + 136.0f, kListX + 18 + text_width(s.name, 26.0f)), 30, kPreviewX + kPreviewW, 56, scaled(light_now_, 0.93f));
  text(c, kListX + 4, 8, 13.0f, kLabel.alpha(0.75f), cos_name(s.stage, s.subject) + (s.stage ? "" : " (" + CosmeticsUi::costume_name(s.subject, s.costume) + (s.slot ? ", added " + std::to_string(s.slot) : "") + ")") + " >", 0.15f);
  text(c, kListX + 4, 28, 26.0f, Color(224, 224, 238), s.name, 0.2f);
  cosmetics_->draw_editor(c, menu_paint());
}

#include "audio_pages.inc"
#include "nucleus_pages.inc"

}  // namespace launcher
