// The results screen's highlights offline (app/launcher/highlights.cpp): the KOs picked from a replay, the reel, and any
// of its frames drawn as the results screen draws them. Built and run by build_check.sh (Linux or MinGW).
//   highlights_check <model_files folder> <main.dol> <replay.slp> [<output folder> [big] [<reel frame>...]]
//   highlights_check <model_files folder> <main.dol> <replay.slp> <output folder> tabs
// Prints the KOs, how long they took to load, and the slowest frame of one turn of the reel; writes the frames asked for
// (counted from the reel's start) as .ppm. tabs: the big window's Timeline driven by presses, each step's picture and what
// it cost, and the replay page's picture (tests what the results screen's host does, without its thread).
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "canvas.h"
#include "gx_core.h"
#include "gxmini.h"
#include "highlights.h"
#include "host.h"
#include "launcher.h"
#include "settings.h"

namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }
using namespace launcher;

namespace {
std::string g_dir;
std::vector<uint8_t> g_dol;
bool read_file(const std::string& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
bool dol_read(uint32_t addr, void* dst, uint32_t size) {
  const uint8_t* b = g_dol.data();
  for (int i = 0; g_dol.size() >= 0x100 && i < 18; ++i) {
    const uint32_t off = be32(b + 4 * i), a = be32(b + 72 + 4 * i), z = be32(b + 144 + 4 * i);
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) {
      std::memcpy(dst, b + off + (addr - a), size);
      return true;
    }
  }
  return false;
}
double ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) { std::printf("usage: %s <model_files> <main.dol> <replay.slp> [<out> [big] [<reel frame>...]]\n", argv[0]); return 2; }
  g_dir = std::string(argv[1]) + "/";
  std::vector<uint8_t> f;
  if (!read_file(argv[2], g_dol) || !read_file(argv[3], f) || f.size() < 16) { std::printf("cannot read the files\n"); return 1; }
  std::vector<uint8_t> ram(0x08000000);
  host::ram = ram.data();
  const size_t raw = std::min((size_t)be32(f.data() + 11), f.size() - 15);
  const std::vector<uint8_t> stream(f.begin() + 15, f.begin() + 15 + (std::ptrdiff_t)raw);
  app::Settings settings;
  Environment env;
  env.live = true;
  env.disc_file = [](const std::string& name, std::vector<uint8_t>& out) { return read_file(g_dir + name, out); };
  env.dol_read = dol_read;
  Canvas canvas;
  Menu menu(settings, env);
  std::vector<Highlight> list;
  replay::Stats found;
  replay::compute_stats(stream, found);
  double from = ms();
  const bool ok = menu.highlights_load(canvas, stream, list, found.combos);
  std::printf("%s: %zu highlights, loaded in %.0f ms, %u KB\n", ok ? "ok" : "none", list.size(), ms() - from, canvas.memory_used() / 1024);
  for (const Highlight& h : list) {
    if (h.hits) std::printf("  P%d %d hits P%d +%d%%  %d:%02d  frames %d to %d (ends %d)\n", h.by + 1, h.hits, h.who + 1, h.damage, h.ko / 3600, h.ko / 60 % 60, h.from, h.to, h.ko);
    else std::printf("  P%d KO'd P%d  %d:%02d  frames %d to %d (KO %d)\n", h.by + 1, h.who + 1, h.ko / 3600, h.ko / 60 % 60, h.from, h.to, h.ko);
  }
  if (!ok || argc < 5) return ok ? 0 : 3;
  const std::string out = std::string(argv[4]) + "/";
  if (argc > 5 && !std::strcmp(argv[5], "tabs")) {
    replay::Stats stats;
    if (!replay::compute_stats(stream, stats)) { std::printf("no statistics\n"); return 1; }
    stats.summary.clips = {stats.summary.last_frame * 2 / 3};
    menu.results_match(&stats);
    const auto picture = [&](int w, int h, uint8_t format) {
      const std::vector<uint8_t> none((size_t)w * h * (format == RGBA8 ? 4 : 2));
      return canvas.upload(none.data(), none.size(), w, h, format);
    };
    const Texture held = picture(Menu::kHeldW, Menu::kHeldH, RGB565), page = picture(640, 480, RGB565), under = picture(640, 480, RGBA8);
    GxMini g;
    g.ram = host::ram;
    const auto shot = [&](const char* name) {
      gx::g_fifo.clear();
      canvas.end_frame(Color(0, 0, 0));
      g.clear(0, 0, 0);
      g.run(gx::g_fifo);
      if (name) g.save_ppm((out + name + ".ppm").c_str());
    };
    menu.timeline_open(list[0].by, list[0].who, list[0].ko);
    const Buttons none;
    struct Step { const char* name; bool Buttons::*press; int frames; };
    const Step steps[] = {{"tab_open", nullptr, 3}, {"tab_play", &Buttons::a, 120}, {"tab_next", &Buttons::down, 1}, {"tab_one", &Buttons::c_left, 1},
                          {"tab_back", &Buttons::left, 1}, {"tab_clip", &Buttons::down, 1}, {"tab_moving", &Buttons::z, 6}, {"tab_lanes", &Buttons::z, 1},
                          {"tab_slow", &Buttons::c_down, 30}, {"tab_zoom2", &Buttons::z, 30}, {"tab_simple", &Buttons::z, 30}, {"tab_simple_cut", &Buttons::x, 4},
                          {"tab_no_cut", &Buttons::b, 1}, {"tab_zoom", &Buttons::z, 30}, {"tab_cut", &Buttons::x, 4},
                          {"tab_use", &Buttons::a, 20}, {"tab_refused", &Buttons::a, 3}};
    int32_t at = list[0].from;
    menu.highlights_seek(at);
    for (const Step& s : steps) {
      Buttons b;
      if (s.press) b.*s.press = true;
      double seek = 0, worst_draw = 0;
      bool back = false;
      for (int k = 0; k < s.frames; ++k) {
        menu.results_tick(false);
        menu.timeline_step(k ? none : b, &back);
        const int32_t want = menu.timeline_frame();
        from = ms();
        if (want < at || want - at > 6) menu.highlights_seek(want);
        seek = std::max(seek, ms() - from);
        at = want;
        from = ms();
        canvas.begin_frame();
        canvas.rect(0, 0, 640, 480, Color(0, 0, 0));
        const bool last = k + 1 == s.frames;
        menu.timeline_draw(canvas, at, true, nullptr, last ? &held : nullptr, Texture(), 1);
        worst_draw = std::max(worst_draw, ms() - from);
        if (last) shot(s.name); else { gx::g_fifo.clear(); canvas.end_frame(Color(0, 0, 0)); gx::g_fifo.clear(); }
      }
      std::printf("%-12s frame %5d  made ready in %5.1f ms, drawn in %4.1f ms\n", s.name, at, seek, worst_draw);
    }
    menu.results_say("");
    {   // random presses, each frame drawn (the models only every 20th)
      uint32_t seed = 7;
      double worst = 0;
      bool back = false;
      for (int k = 0; k < 6000; ++k) {
        Buttons b;
        bool* const keys[] = {&b.up, &b.down, &b.left, &b.right, &b.a, &b.b, &b.x, &b.z, &b.l, &b.r, &b.c_left, &b.c_right, &b.c_up, &b.c_down};
        seed = seed * 1664525 + 1013904223;
        if ((seed >> 16) % 5 == 0) *keys[(seed >> 20) % 14] = true;
        menu.results_tick(false);
        menu.timeline_step(b, &back);
        const bool ready = k % 20 == 0;
        if (ready) menu.highlights_seek(at = menu.timeline_frame());
        from = ms();
        canvas.begin_frame();
        menu.timeline_draw(canvas, at, ready, &held, nullptr, Texture(), 1);
        worst = std::max(worst, ms() - from);
        gx::g_fifo.clear(); canvas.end_frame(Color(0, 0, 0)); gx::g_fifo.clear();
      }
      std::printf("6000 random presses, worst frame %.1f ms\n", worst);
      while (menu.timeline_cut() || menu.timeline_use()) { Buttons b; b.b = true; menu.timeline_step(b, &back); }
    }
    canvas.begin_frame();
    menu.timeline_draw(canvas, at, false, &held, nullptr, Texture(), 1);
    shot("tab_held");
    menu.timeline_close();
    from = ms();
    menu.results_page_load(canvas);
    std::printf("the replay page's art in %.0f ms, %u KB in all\n", ms() - from, canvas.memory_used() / 1024);
    canvas.begin_frame();
    canvas.rect(0, 0, 640, 480, Color(40, 60, 90));   // the game's picture, to come back whole round the tab's inside
    menu.results_page_picture(canvas, page, under);
    menu.results_page_draw(canvas, page, 1);
    shot("tab_page");
    return 0;
  }
  int a = 5;
  const bool big = a < argc && !std::strcmp(argv[a], "big");
  if (big) ++a;
  std::vector<int> shots;
  for (; a < argc; ++a) shots.push_back(std::atoi(argv[a]));
  HighlightReel reel(list);
  int32_t turn = 0;
  for (const Highlight& h : list) turn += h.length();
  GxMini g;
  g.ram = host::ram;
  double worst = 0, sum = 0, jump = 0;
  int worst_at = 0;
  for (int k = 0; k < turn + 2; ++k) {
    if (reel.last_frame()) {   // the host does it on a thread
      from = ms();
      menu.highlights_seek(reel.coming());
      jump = std::max(jump, ms() - from);
    }
    from = ms();
    canvas.begin_frame();
    canvas.rect(0, 0, 640, 480, Color(40, 60, 90));   // stands for the game's picture
    if (big) menu.highlights_draw(canvas, 61, 48, 579, 436, reel.frame(), reel.bright());
    else menu.highlights_draw(canvas, 197, 192, 445, 378, reel.frame(), reel.bright());
    const double took = ms() - from;
    sum += took;
    if (took > worst) { worst = took; worst_at = k; }
    gx::g_fifo.clear();
    canvas.end_frame(Color(0, 0, 0));
    if (std::find(shots.begin(), shots.end(), k) != shots.end()) {
      g.clear(0, 0, 0);
      g.run(gx::g_fifo);
      g.save_ppm((out + "reel_" + std::to_string(k) + ".ppm").c_str());
    }
    reel.step();
  }
  std::printf("a turn of the reel: %d frames, %.2f ms each, the slowest %.1f ms (frame %d); getting a highlight ready: up to %.1f ms\n", turn, sum / (turn + 2), worst, worst_at, jump);
  return 0;
}
