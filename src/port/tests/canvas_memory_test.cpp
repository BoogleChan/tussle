// The launcher's memory (app/launcher/canvas.*) in each engine's layout: pictures, models and palettes stay in their own
// ranges, two canvases don't overlap, what is released is given again, and palettes are always where GX can load them.
// From port/: g++ -std=c++17 -Itests/hit_effects/stub -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle
//   -Iruntime/gx tests/canvas_memory_test.cpp app/launcher/canvas.cpp -o canvas_memory_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstring>
#include <vector>
#include "canvas.h"
#include "gx_core.h"
#include "host.h"
namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }
using namespace launcher;

static int failed = 0, checks = 0;
static void check(bool ok, const char* what) { ++checks; if (!ok) { ++failed; std::printf("FAILED: %s\n", what); } }
static bool in(uint32_t at, uint32_t size, uint32_t from, uint32_t to) { return at >= from && at + size <= to; }

static void layout(const char* name, bool apart) {
  std::printf("%s\n", name);
  std::vector<uint8_t> tex(64 * 64, 7), pal(512, 9), model(4096, 3);
  const uint32_t pf = apart ? Canvas::kPaletteFirst : Canvas::kFirst, pl = apart ? Canvas::kPaletteLimit : Canvas::kLimit;
  Canvas a, b;
  b.memory_upper();
  const Texture t = a.upload(tex.data(), tex.size(), 64, 64, 9, pal.data(), 256, 2);
  const Texture u = b.upload(tex.data(), tex.size(), 64, 64, 9, pal.data(), 256, 2);
  check(in(t.addr, 4096, Canvas::kFirst, Canvas::kLimit) && in(t.tlut_addr, 512, pf, pl), "a picture and its palette in their ranges");
  check(t.tlut_addr + 512 <= Canvas::kPaletteReach && u.tlut_addr + 512 <= Canvas::kPaletteReach, "palettes where GX reaches");
  check(u.addr >= Canvas::kFirst + (Canvas::kLimit - Canvas::kFirst) / 2 - 32 && u.tlut_addr >= pf + (pl - pf) / 2 - 32, "the second canvas in the upper half");
  check(a.palette_address(t.tlut_addr, 256) == t.tlut_addr, "a picture's palette is loaded from where it is");
  const Canvas::Mark m = a.memory_mark();
  const uint32_t used = a.memory_used();
  // Models: a palette inside one is copied down, once, and follows rewrite.
  const uint32_t at = a.upload_raw(model.data(), model.size());
  const uint32_t low = a.palette_address(at + 1024, 256);
  check(in(low, 512, apart ? pf : 0, apart ? pl : Canvas::kPaletteReach) && low + 512 <= Canvas::kPaletteReach, "a model's palette where GX reaches");
  check(!std::memcmp(host::ram + low, model.data() + 1024, 512) && a.palette_address(at + 1024, 256) == low, "copied, once");
  std::vector<uint8_t> other(512, 77);
  a.rewrite(at + 1024, other.data(), other.size());
  check(!std::memcmp(host::ram + low, other.data(), 512), "a rewritten model's palette: its copy too");
  a.rewrite(t.tlut_addr, other.data(), other.size());
  check(!std::memcmp(host::ram + t.tlut_addr, other.data(), 512), "a picture's palette rewritten");
  const Texture x = a.upload(tex.data(), tex.size(), 64, 64, 9, pal.data(), 256, 2);
  a.memory_release(m);
  check(a.memory_used() == used && a.memory_mark().palette == m.palette, "released to the mark");
  const Texture y = a.upload(tex.data(), tex.size(), 64, 64, 9, pal.data(), 256, 2);
  check(y.addr <= x.addr && y.tlut_addr <= x.tlut_addr && y.addr >= t.addr + 4096, "given again, past what is kept");
  const uint32_t at2 = a.upload_raw(model.data(), model.size());
  check(at2 == at || !apart, "the model's room given again");
  check(!std::memcmp(host::ram + a.palette_address(at2 + 1024, 256), model.data() + 1024, 512), "a palette at a freed address is copied again");
  // Many turns of a page's load and release: nothing leaks.
  const Canvas::Mark n = a.memory_mark();
  bool same = true;
  for (int i = 0; i < 20000; ++i) {
    const uint32_t r = a.upload_raw(model.data(), model.size());
    same &= r && a.palette_address(r, 256) + 512 <= Canvas::kPaletteReach && a.upload(tex.data(), tex.size(), 64, 64, 9, pal.data(), 256, 2);
    a.memory_release(n);
  }
  check(same && a.memory_mark().low == n.low && a.memory_mark().palette == n.palette, "20,000 loads and releases");
  // Full: refused, never past the end.
  std::vector<uint8_t> big(1024 * 1024 * 4, 1);
  int got = 0;
  for (Texture z; (z = a.upload(big.data(), big.size(), 1024, 1024, 6)); ++got) if (!in(z.addr, (uint32_t)big.size(), Canvas::kFirst, Canvas::kLimit)) { check(false, "past the end"); break; }
  std::printf("  %d pictures of 4 MB fit\n", got);
  check(got >= (apart ? 7 : 2) && got < 9, "as many as there is room for");
}

int main() {
  static std::vector<uint8_t> ram(0x0B200000);
  host::ram = ram.data();
  layout("the Recomp", false);
  Canvas::set_high_region(0x04000000u, 0x08000000u);
  Canvas::set_region(0x032C0000u, 0x04000000u);
  layout("Native, the pictures' own memory taken", false);
  Canvas::set_picture_region(0x09000000u, 0x0B200000u, 0x032C0000u, 0x04000000u);
  check(Canvas::kLimit - Canvas::kFirst >= 32u << 20, "32 MB for pictures");
  check(Canvas::kXfb < 0x0B200000u && Canvas::kGamePicture >= Canvas::kLimit, "the fixed areas after them");
  layout("Native", true);
  Canvas::set_picture_region(0x09000000u, 0x0B200000u, 0x03F00000u, 0x04000000u);
  layout("Native, the largest game library", true);
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed != 0;
}
