// Offline check of the ping display (gx_osd.*): Melee's font over the game's picture, the pixel font at 240p, and
// the lines in the black bar, drawn over a match picture. The font comes from an extracted main.dol.
//   ping_display_check <main.dol> <640x480 picture.ppm> <out folder>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "gx_osd.h"
#include "gxmini.h"

static std::vector<uint8_t> g_dol;
static double g_now = 1.0;
namespace host {
inline std::vector<std::pair<uint32_t, uint32_t>> writes;   // gxmini's stub: guest memory written since
double now_seconds() { return g_now; }
void log(const char* f, ...) { std::printf("log: %s\n", f); }
bool dol_data_read(uint32_t a, void* dst, uint32_t n) {
  const auto be = [](const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; };
  for (int i = 0; i < 18 && !g_dol.empty(); ++i) {
    const uint32_t o = be(&g_dol[i * 4]), s = be(&g_dol[0x48 + i * 4]), l = be(&g_dol[0x90 + i * 4]);
    if (l && a >= s && a + n <= s + l) { std::memcpy(dst, &g_dol[o + a - s], n); return true; }
  }
  return false;
}
}
static std::vector<uint8_t> read(const char* p) {
  std::vector<uint8_t> v; FILE* f = std::fopen(p, "rb"); if (!f) return v;
  std::fseek(f, 0, SEEK_END); v.resize(std::ftell(f)); std::rewind(f); if (std::fread(v.data(), 1, v.size(), f)) {} std::fclose(f); return v;
}
static int g_fails = 0, g_oks = 0;
static void expect(bool ok, const char* what) { if (ok) ++g_oks; else std::printf("FAIL: %s\n", what); g_fails += !ok; }
// Frames until every picture is made; the slowest one is what the game can feel.
template <class F> static void settle(F&& frame, const char* what, int frames = 12) {
  double worst = 0;
  for (int i = 0; i < frames; ++i) {
    const auto t0 = std::chrono::steady_clock::now();
    frame();
    worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  }
  std::printf("%s: the slowest frame %.2f ms\n", what, worst);
}
// The commands with their line pictures put in a pretend guest memory, which gxmini reads.
static void draw(GxMini& g, std::vector<uint8_t> cmds, std::vector<uint8_t>& ram) {
  uint32_t next = 0; int n = 0;
  for (size_t i = 0; i + 5 <= cmds.size(); ++i) {
    if (cmds[i] != 0x61 || cmds[i + 1] != 0x94) continue;
    const uint32_t v = cmds[i + 2] << 16 | cmds[i + 3] << 8 | cmds[i + 4];
    const auto t = gx::osd::line_texels(v << 5);
    expect(t != nullptr, "a line's texture is found by its address");
    if (!t) return;
    std::memcpy(&ram[next], t->image.data(), t->image.size());
    cmds[i + 2] = next >> 21; cmds[i + 3] = next >> 13; cmds[i + 4] = next >> 5;
    next += ((uint32_t)t->image.size() + 31) & ~31u; ++n;
  }
  host::writes.emplace_back(0, (uint32_t)ram.size());
  g.ram = ram.data(); g.run(cmds);
  std::printf("%zu bytes of commands, %d pictures, %d primitives\n", cmds.size(), n, g.prims);
}
static void save(const std::string& p, int w, int h, const std::vector<uint8_t>& rgb) {
  FILE* f = std::fopen(p.c_str(), "wb"); std::fprintf(f, "P6\n%d %d\n255\n", w, h); std::fwrite(rgb.data(), 1, rgb.size(), f); std::fclose(f);
}
int main(int argc, char** argv) {
  using namespace gx::osd;
  if (argc < 4) return 2;
  g_dol = read(argv[1]);
  const std::vector<uint8_t> pic = read(argv[2]);
  const std::string out = argv[3];
  const uint8_t* rgb = pic.data() + pic.size() - 640 * 480 * 3;
  std::vector<uint8_t> ram(16 << 20), cmds;
  const std::vector<PingLine> lines = {{1, "Falcon", 42}, {2, "WWWWWWWWWWWWWWW", 118, 0xFF80C0}, {3, "\xE9\x88\xB4\xE6\x9C\xA8\xE3\x82\xAB\xE3\x83\xBC\xE3\x83\x93\xE3\x82\xA3", 231}};
  auto fresh = [&](GxMini& g) { g.clear(0, 0, 0); for (int i = 0; i < 640 * 480 * 3; ++i) g.fb[i] = rgb[i] / 255.0f; };

  expect(!take_commands(cmds, true) && !in_bar(), "nothing before a match");
  set_ping_lines(lines);
  { GxMini g; fresh(g); expect(take_commands(cmds, true), "pixel font without the disc's font"); draw(g, cmds, ram); }
  load_font();
  set_window(0, 1080, 1);
  { GxMini g; fresh(g); expect(!in_bar() && take_commands(cmds, true), "no bar: over the game");
    settle([&] { take_commands(cmds, true); }, "over the game at 1x");
    draw(g, cmds, ram); g.save_ppm((out + "/over_480.ppm").c_str()); }
  set_window(0, 1080, 3);
  settle([&] { take_commands(cmds, true); }, "over the game at 3x");
  { auto next = lines; next[0].ping_ms = 47; set_ping_lines(next); settle([&] { take_commands(cmds, true); }, "a new ping at 3x", 1); }
  set_ping_lines(lines);
  set_output(true, true);
  { GxMini g; fresh(g); expect(take_commands(cmds, true), "240p: the pixel font"); draw(g, cmds, ram); g.save_ppm((out + "/over_240p.ppm").c_str()); }
  // Any name at 240p: clear of the match timer, which starts at x 245.
  for (const char* name : {"", "A", "Falcon", "WWWWWWWWW", "Royal Syrup", "WWWWWWWWWWWWWWW", "\xE9\x88\xB4\xE6\x9C\xA8\xE3\x82\xAB\xE3\x83\xBC\xE3\x83\x93\xE3\x82\xA3\xE9\x88\xB4\xE6\x9C\xA8\xE9\x88\xB4\xE6\x9C\xA8\xE9\x88\xB4\xE6\x9C\xA8"}) {
    set_ping_lines({{1, name, 999}, {2, "Falcon", 42}, {3, "FalconPunchKing", 118}});
    GxMini g; g.clear(1, 0, 1); take_commands(cmds, true); draw(g, cmds, ram);
    int right = 0;
    for (int y = 0; y < 480; ++y) for (int x = 0; x < 640; ++x) if (g.fb[(y * 640 + x) * 3 + 1] > 0 || g.fb[(y * 640 + x) * 3] < 1) right = std::max(right, x);
    expect(right < 240, "240p: clear of the timer");
    if (std::strlen(name) == 11) g.save_ppm((out + "/long_240p.ppm").c_str());
  }
  set_ping_lines(lines);
  set_window(240, 1080, 3);
  expect(!in_bar(), "a CRT or the MiSTer never uses the bar");
  set_output(false, false);
  struct { int w, h, bar; bool fits; const char* name; } screens[] = {
      {1920, 1080, 240, true, "1080p 4:3"}, {1920, 1080, 303, true, "1080p 73:60"}, {2560, 1440, 320, true, "1440p 4:3"},
      {3440, 1440, 844, true, "ultrawide"}, {1280, 720, 160, true, "720p 4:3"}, {1920, 1200, 160, true, "16:10 4:3"},
      {1440, 1080, 63, false, "4:3 screen, 73:60 picture"}, {640, 480, 0, false, "no bar"}};
  for (const auto& s : screens) {
    set_window(s.bar, s.h, 3);
    expect(in_bar() == s.fits, s.name);
    settle([&] { bar_lines(s.bar, s.h); }, s.name);
    const auto pictures = bar_lines(s.bar, s.h);
    expect(pictures.size() == (s.fits ? 9u : 0u), "its lines");
    for (const auto& p : pictures) for (const auto& q : pictures)
      if (&p != &q) expect(p.x + p.w <= q.x || q.x + q.w <= p.x || p.y + p.h <= q.y || q.y + q.h <= p.y, "no picture over another");
    if (!s.fits) continue;
    std::vector<uint8_t> img((size_t)s.bar * s.h * 3, 0), px;
    for (const auto& p : pictures) {
      expect(p.x >= 0 && p.x + p.w <= s.bar && p.y + p.h <= s.h && !(p.texture_w & 3) && !(p.texture_h & 3), "inside the bar");
      gx::decode_texture(p.texels->image.data(), p.texture_w, p.texture_h, 6, nullptr, 0, px);
      for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) std::memcpy(&img[((size_t)(p.y + y) * s.bar + p.x + x) * 3], &px[((size_t)y * p.w + x) * 4], 3);
    }
    save(out + "/bar_" + std::to_string(s.h) + "_" + std::to_string(s.bar) + ".ppm", s.bar, s.h, img);
  }
  set_window(240, 1080, 3);
  const auto a = bar_lines(240, 1080), b = bar_lines(240, 1080);
  expect(a[0].texels == b[0].texels, "unchanged lines are not drawn again");
  g_now = 3.0;
  expect(!in_bar() && bar_lines(240, 1080).empty() && !take_commands(cmds, true), "gone a second after the last update");
  // The notice (the clip buttons): over the delay text, out of its middle and back into it.
  for (int scale : {1, 3}) {
    set_window(240, 1080, scale);
    show_notice("Saved 0:12");
    const std::string at = out + "/notice_" + std::to_string(scale) + "x_";
    int shown_for = 0;
    for (int f = 0; f <= 140; ++f, g_now += 1 / 60.0) {
      const bool any = take_commands(cmds, false);
      shown_for += any;
      if (f == 60) settle([&] { take_commands(cmds, false); }, "the notice", 3);
      if (f != 0 && f != 3 && f != 6 && f != 60 && f != 105) continue;
      GxMini g; fresh(g);
      if (any) draw(g, cmds, ram);
      g.save_ppm((at + std::to_string(f) + ".ppm").c_str());
      for (int y = 0; y < 480; ++y) for (int x = 0; x < 640; ++x)
        if (x < 535 || x > 616 || y < 439 || y > 460) if (g.fb[(y * 640 + x) * 3] != rgb[(y * 640 + x) * 3] / 255.0f) { expect(false, "only its own place"); y = 480; break; }
    }
    expect(shown_for >= 107 && shown_for <= 111, "10 frames to open, 90 there, 10 to close");
  }
  show_notice("Saved 0:12");
  for (int f = 0; f < 50; ++f, g_now += 1 / 60.0) take_commands(cmds, false);
  show_notice("Saved 0:13");
  { int more = 0; for (int f = 0; f < 200; ++f, g_now += 1 / 60.0) more += take_commands(cmds, false); expect(more >= 107 && more <= 111, "pressed again: the wait starts again"); }
  set_ping_lines(lines);
  show_notice("Saved 9:59");
  g_now += 0.2;
  { size_t alone = take_commands(cmds, false) ? cmds.size() : 0; expect(take_commands(cmds, true) && cmds.size() > alone && alone, "with the ping lines"); }
  // The song's name (Cosmetics > Audio): in from the right at the top right, there, and out again; alone on the screen.
  g_now += 5.0;
  expect(!take_commands(cmds, false), "nothing left of the notice");
  for (int scale : {1, 3}) {
    set_window(240, 1080, scale);
    show_song(scale == 1 ? "Night Drive" : "A Song With A Very Long Name Indeed, Longer Than Fits");
    const std::string at = out + "/song_" + std::to_string(scale) + "x_";
    int shown_for = 0;
    for (int f = 0; f <= 280; ++f, g_now += 1 / 60.0) {
      const bool any = take_commands(cmds, false);
      shown_for += any;
      if (f != 0 && f != 6 && f != 12 && f != 120 && f != 245) continue;
      GxMini g; fresh(g);
      if (any) draw(g, cmds, ram);
      g.save_ppm((at + std::to_string(f) + ".ppm").c_str());
      bool inside = true, ink = false;
      for (int y = 0; y < 480; ++y) for (int x = 0; x < 640; ++x) {
        const bool changed = g.fb[(y * 640 + x) * 3] != rgb[(y * 640 + x) * 3] / 255.0f || g.fb[(y * 640 + x) * 3 + 2] != rgb[(y * 640 + x) * 3 + 2] / 255.0f;
        if (changed && (y < 29 || y > 71 || x < 250)) inside = false;
        ink = ink || changed;
      }
      expect(inside, "the song's name: only its own place");
      if (f == 120) expect(ink, "the song's name is there");
    }
    expect(shown_for >= 252 && shown_for <= 256, "the song's name: 254 frames");
  }
  show_song("Night Drive");
  show_notice("Saved 0:12");
  g_now += 0.5;
  { size_t n = take_commands(cmds, false) ? cmds.size() : 0; expect(n > 0, "the song's name with the notice"); GxMini g; fresh(g); draw(g, cmds, ram); g.save_ppm((out + "/song_with_notice.ppm").c_str()); }
  std::printf("%d passed, %d failed\n", g_oks, g_fails);
  return g_fails != 0;
}
