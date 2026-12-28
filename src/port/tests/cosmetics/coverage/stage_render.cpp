// Cosmetics: what a skin can't reach on a stage (docs/cosmetics-2026-12-22.md, "Stages"). Every stage is drawn as the
// disc has it and again with one color none of it has (magenta) on everything a stage skin lets a player color; a pixel
// that kept a color of its own is something the skin didn't reach. Twice a stage: as a match begins and five seconds in.
//   stage_render <model_files folder> <main.dol> <output folder> <"all" or stage ids: 8,12> [zoom]
// Writes s<stage>_<frame>_was.ppm and _new.ppm and prints, a stage, how much of the picture kept its color.
// Built as tests/stage_view is (its build.sh's sources, this file for stage_view.cpp, and runtime/cosmetics/skin.cpp,
// places.cpp). SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "canvas.h"
#include "gxmini.h"
#include "skin.h"
#include "stage_model.h"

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
  if (g_dol.size() < 0x100) return false;
  const uint8_t* b = g_dol.data();
  for (int i = 0; i < 18; ++i) {
    const uint32_t off = be32(b + 4 * i), a = be32(b + 72 + 4 * i), z = be32(b + 144 + 4 * i);
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) { std::memcpy(dst, b + off + (addr - a), size); return true; }
  }
  return false;
}
std::vector<int> numbers(const std::string& s) {
  std::vector<int> out;
  for (size_t i = 0; i < s.size();) { out.push_back(std::atoi(s.c_str() + i)); i = s.find(',', i); if (i == std::string::npos) break; ++i; }
  return out;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) { std::printf("usage: %s <model_files> <main.dol> <out> <all|ids> [zoom]\n", argv[0]); return 2; }
  g_dir = std::string(argv[1]) + "/";
  if (!read_file(argv[2], g_dol)) { std::printf("cannot read %s\n", argv[2]); return 1; }
  std::vector<int> ids = numbers(argv[4]);
  if (std::string(argv[4]) == "all") { ids.clear(); for (int i = 2; i <= 32; ++i) if (i != 21 && i != 26) ids.push_back(i); }
  const std::vector<int> frames = {0, 300};
  const float zoom = argc > 5 ? (float)std::atof(argv[5]) : 1.0f;
  FighterFiles files;
  files.dol_read = dol_read;
  static bool painted = false;
  static int files_painted = 0;
  // A stage's file with every color a skin reaches in it made magenta (a whole change of each of its parts).
  files.disc_file = [](const char* name, std::vector<uint8_t>& o) {
    if (!read_file(g_dir + name, o)) return false;
    const std::string n = name;
    if (!painted || n.compare(0, 2, "Gr") != 0) return true;
    cosmetics::DatFile f;
    if (!f.load(o)) return true;
    cosmetics::Skin skin;
    skin.stage = true; skin.id = "0000000000000000"; skin.name = "paint";
    const std::vector<cosmetics::Part> parts = cosmetics::scan_stage(f, n);
    for (const cosmetics::Part& p : parts) {
      cosmetics::Edit e;
      e.file = n; e.part = p.joint; e.whole = true;
      for (cosmetics::Rgb c : cosmetics::colours_of(f, p.surfaces)) e.colours.push_back({c, {255, 0, 255}});
      skin.edits.push_back(e);
    }
    for (const cosmetics::Write& w : cosmetics::file_bytes(f, parts, &skin))
      if (0x20 + (size_t)w.at + w.bytes.size() <= o.size()) std::memcpy(o.data() + 0x20 + w.at, w.bytes.data(), w.bytes.size());
    ++files_painted;
    return true;
  };
  int failed = 0;
  for (int id : ids) {
   std::map<int, std::vector<float>> was;
   for (int pass = 0; pass < 2; ++pass) {
    painted = pass == 1;
    Canvas canvas;
    StageModel stage;
    // STAGE_REPLAY: a replay on this stage, for what its events change (Pokemon Stadium's grounds, Dream Land's
    // wind); the frames asked for are then the match's own.
    replay::Frames fr;
    std::string why;
    const char* slp = std::getenv("STAGE_REPLAY");
    if (slp && !replay::load_frames(slp, fr, &why)) { std::printf("%s\n", why.c_str()); return 1; }
    if (!stage.load(canvas, files, id, slp ? &fr : nullptr)) { std::printf("stage %d: did not load\n", id); ++failed; continue; }
    const StageCamera& sc = stage.camera();
    const int chars[4] = {-1, -1, -1, -1};
    stage.set_match(slp ? &fr : nullptr, 0, chars, nullptr);
    GxMini g;
    g.ram = host::ram;
    for (int f : frames) {
      stage.update((float)(slp ? f - fr.first : f));
      if (const char* where = std::getenv("STAGE_WHERE")) {   // "2:1": joint 1 of group 2 in the world
        const std::vector<int> n = numbers(std::string(where).replace(std::string(where).find(':'), 1, ","));
        float at[3];
        if (n.size() == 2 && stage.joint_place(n[0], n[1], at)) std::printf("  frame %d: group %d joint %d at %.3f %.3f %.3f\n", f, n[0], n[1], at[0], at[1], at[2]);
      }
      View3D v;
      v.x = 0; v.y = 0; v.w = 640; v.h = 480;
      const float cx = sc.centre[0] + (sc.left + sc.right) * 0.5f, cy = sc.centre[1] + (sc.top + sc.bottom) * 0.5f;
      const float half = std::max((sc.top - sc.bottom) * 0.5f, (sc.right - sc.left) * 0.5f * 0.75f) / zoom;
      const float dist = half / std::tan(sc.fov * 0.5f * 3.14159265f / 180.0f);
      const float eye[3] = {cx, cy + dist * 0.12f, dist}, at[3] = {cx, cy, 0};
      v.view = View3D::look_at(eye, at);
      v.fov_y = sc.fov; v.aspect = 1.2173333f; v.near_z = 1.0f; v.far_z = 16384.0f;
      v.lights = &stage.lights();
      v.fog = stage.fog();
      canvas.begin_frame();
      Color back(0, 0, 0);
      // (Black behind it, not the fog's color: what a stage's fog leaves bare is not a skin's to color yet, and would count.)
      canvas.rect(0, 0, 640, 480, back);
      stage.draw(canvas, v);
      gx::g_fifo.clear();
      canvas.end_frame(Color(0, 0, 0));
      g.clear(0, 0, 0);
      g.run(gx::g_fifo);
      g.save_ppm((std::string(argv[3]) + "/s" + std::to_string(id) + "_" + std::to_string(f) + (pass ? "_new.ppm" : "_was.ppm")).c_str());
      if (!pass) { was[f] = g.fb; continue; }
      // What kept its color: drawn (not the black around it), as it was, and neither grey nor magenta.
      size_t drawn = 0, kept = 0;
      const std::vector<float>& w = was[f];
      for (size_t i = 0; i + 2 < g.fb.size() && i + 2 < w.size(); i += 3) {
        const float r = g.fb[i], gr = g.fb[i + 1], b = g.fb[i + 2];
        if (w[i] + w[i + 1] + w[i + 2] < 0.06f) continue;
        ++drawn;
        const float hi = std::max({r, gr, b}), lo = std::min({r, gr, b});
        const bool magenta = r > gr + 0.06f && b > gr + 0.06f;
        const bool same = std::fabs(r - w[i]) + std::fabs(gr - w[i + 1]) + std::fabs(b - w[i + 2]) < 0.06f;
        if (same && !magenta && hi - lo > 0.12f) ++kept;
      }
      std::printf("  stage %2d %-10s frame %3d: %5.1f%% of %zu drawn pixels kept a color\n", id, stage.file(), f, drawn ? 100.0 * (double)kept / (double)drawn : 0.0, drawn);
    }
   }
  }
  return failed ? 1 : 0;
}
