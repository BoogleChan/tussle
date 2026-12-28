// Training CE's event clips offline (app/launcher/event_clip.cpp): a clip opened, loaded and drawn as the event menu's
// television shows it, or larger. Built and run by build_check.sh (MinGW or Linux).
//   clip_check <model_files folder> <main.dol> <clip> [<output folder> <scale> <frame>...]
// Prints what it took and the slowest frame of the whole clip; writes the frames asked for (counted from the clip's
// first) as .ppm. scale: the television's 173.5 by 99.5 times this.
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
#include "event_clip.h"
#include "gx_core.h"
#include "gxmini.h"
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
  if (argc < 4) { std::printf("usage: %s <model_files> <main.dol> <clip> [<out> <scale> <frame>...]\n", argv[0]); return 2; }
  g_dir = std::string(argv[1]) + "/";
  std::vector<uint8_t> f;
  if (!read_file(argv[2], g_dol) || !read_file(argv[3], f)) { std::printf("cannot read the files\n"); return 1; }
  EventClip clip;
  if (!open_clip(f.data(), f.size(), clip)) { std::printf("not a clip\n"); return 1; }
  if (!clip.poles.empty() && (!std::getenv("WAVEDASH_DAT") || !read_file(std::getenv("WAVEDASH_DAT"), clip.pole_file)))
    std::printf("(its poles need WAVEDASH_DAT, Training CE's wavedash.dat)\n");
  std::vector<uint8_t> ram(0x08000000);
  host::ram = ram.data();
  app::Settings settings;
  Environment env;
  env.live = true;
  env.disc_file = [](const std::string& name, std::vector<uint8_t>& out) { return read_file(g_dir + name, out); };
  env.dol_read = dol_read;
  Canvas canvas;
  Menu menu(settings, env);
  double from = ms();
  const bool ok = menu.clip_load(canvas, clip);
  std::printf("%s: %d frames, loaded in %.0f ms, %u KB\n", ok ? "ok" : "can't be shown", clip.to - clip.from + 1, ms() - from, canvas.memory_used() / 1024);
  if (!ok) return 3;
  const float k = argc > 5 ? (float)std::atof(argv[5]) : 1, w = std::min(173.5f * k, 640.0f), h = std::min(99.5f * k, 480.0f);
  double worst = 0, all = 0;
  for (int32_t at = clip.from; at <= clip.to; ++at) {
    from = ms();
    canvas.begin_frame();
    menu.clip_draw(canvas, 0, 0, w, h, clip, at, 1);
    const double took = ms() - from;
    worst = std::max(worst, took);
    all += took;
    bool save = false;
    for (int i = 6; i < argc; ++i) save |= std::atoi(argv[i]) == at - clip.from;
    canvas.end_frame(Color(0, 0, 0));
    if (save) {
      GxMini g;
      g.ram = host::ram;
      g.clear(0, 0, 0);
      g.run(gx::g_fifo);
      char name[64];
      std::snprintf(name, sizeof name, "/f_%04d.ppm", at - clip.from);
      g.save_ppm((std::string(argv[4]) + name).c_str());
    }
    gx::g_fifo.clear();
  }
  std::printf("a frame %.2f ms, the slowest %.2f\n", all / (clip.to - clip.from + 1), worst);
  return 0;
}
