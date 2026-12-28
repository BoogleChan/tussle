// Offline check of app/launcher/portrait_studio.*: every fighter's portrait drawn by the launcher's fighter model in its
// vanilla portrait's pose, saved beside the disc's own to look at; and the measure of each fighter's look. Needs the
// user's own extracted disc files and main.dol, so it is not part of ctest. Built with the launcher's model code and the
// checks' stand-ins for the game, as tools/cosmetics/coverage.py builds its program:
//   python -c "import sys; sys.path.insert(0, 'tools/cosmetics'); import coverage; print(coverage.build('tests/cosmetics/portrait_studio_test.cpp', coverage.STUDIO))"
//   portrait_studio_test <model_files folder> <main.dol> <out folder> [fighter [size]]
//       writes <fighter>_posed.rgba and <fighter>_disc.rgba (136x188; with a size, <fighter>_big.rgba that many times it)
//   portrait_studio_test <model_files folder> <main.dol> <out folder> tune
//       measures each fighter's look against the disc's portrait and prints runtime/cosmetics/portrait_pose.cpp's kLooks
//       and kFaces (run it again after tools/cosmetics/csp_poses.py or the drawing changes; some minutes)
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "gx_core.h"
#include "host.h"
#include "match.h"
#include "portrait_studio.h"
#include "skin.h"
#include "store.h"

using namespace cosmetics;
namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }

static std::string g_in;
static std::vector<uint8_t> g_dol;
static bool read_file(const std::string& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static bool dol_read(uint32_t addr, void* dst, uint32_t size) {
  if (g_dol.size() < 0x100) return false;
  const uint8_t* b = g_dol.data();
  for (int i = 0; i < 18; ++i) {
    const uint32_t off = be32(b + 4 * i), a = be32(b + 72 + 4 * i), z = be32(b + 144 + 4 * i);
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) { std::memcpy(dst, b + off + (addr - a), size); return true; }
  }
  return false;
}
static DatFile file(const std::string& name) {
  DatFile d;
  for (const char* ending : {".usd", ".dat"}) {
    std::vector<uint8_t> b;
    if (read_file(g_in + name.substr(0, name.find('.')) + ending, b) && d.load(std::move(b))) break;
  }
  return d;
}

static double apart(const Bitmap& a, const Bitmap& b, double* sign = nullptr) {
  double sum = 0, lean = 0; int n = 0;
  for (int by = 0; by + 4 <= 188; by += 4)
    for (int bx = 0; bx + 4 <= 136; bx += 4) {
      double ca[3] = {0, 0, 0}, cb[3] = {0, 0, 0}; bool solid = true;
      for (int y = by; y < by + 4 && solid; ++y)
        for (int x = bx; x < bx + 4; ++x) {
          const size_t i = ((size_t)y * 136 + (size_t)x) * 4;
          if (a.rgba[i + 3] != 255 || b.rgba[i + 3] != 255) { solid = false; break; }
          for (size_t k = 0; k < 3; ++k) { ca[k] += a.rgba[i + k]; cb[k] += b.rgba[i + k]; }
        }
      if (!solid) continue;
      for (size_t k = 0; k < 3; ++k) { sum += std::fabs(ca[k] - cb[k]) / 16; lean += (ca[k] - cb[k]) / 16; }
      n += 3;
    }
  if (sign) *sign = n ? lean / n : 0;
  return n ? sum / n : 255;
}


int main(int argc, char** argv) {
  if (argc < 4) { std::printf("portrait_studio_test <model_files> <main.dol> <out folder> [fighter [size] | tune]\n"); return 2; }
  g_in = std::string(argv[1]) + "/";
  read_file(argv[2], g_dol);
  const std::string to = std::string(argv[3]) + "/";
  launcher::FighterFiles files;
  files.dol_read = dol_read;
  files.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_in + name, o); };
  const DatFile portraits = file(std::string(picture_file(Which::Portrait)) + ".dat");
  int failed = 0, made = 0;
  if (argc > 4 && std::string(argv[4]) == "tune") {
    // Each fighter's look, measured: the dials turned one at a time, in steps that halve, as long as the portrait comes
    // nearer the disc's; then each face part's picture.
    double before = 0, after = 0;
    std::string all_faces;
    for (int subject = 0; subject < 26; ++subject) {
      PortraitScene scene;
      if (!portrait_scene(subject, scene)) continue;
      const Bitmap disc = read_bitmap(portraits, Which::Portrait, subject, 0);
      PortraitLook t;
      auto score = [&] { return apart(launcher::studio_portrait(files, subject, 0, &t), disc); };
      const double first = score();
      double best = first;
      float* dial[3] = {&t.gain, &t.around, &t.contrast};
      float step[3] = {0.2f, 0.1f, 0.15f};
      const float most[3] = {2.0f, 0.6f, 1.0f};
      for (int round = 0; round < 4; ++round) {
        for (int k = 0; k < 3; ++k)
          for (int way = -1; way <= 1; way += 2)
            for (;;) {
              const float was = *dial[k];
              *dial[k] = std::clamp(was + (float)way * step[k], k == 0 ? 0.3f : 0.0f, most[k]);
              const double e = *dial[k] == was ? best : score();
              if (e < best - 0.02) { best = e; continue; }
              *dial[k] = was;
              break;
            }
        for (float& st : step) st *= 0.5f;
      }
      // The face: each texture with pictures to choose from wears the one that brings its own corner of the portrait
      // nearest (the pixels the choice changes, in blocks of 2x2); the model's own unless another is clearly nearer.
      std::string faces;
      const int parts = launcher::studio_faces(files, subject, 0);
      for (int part = 0; part < parts; ++part) {
        const Bitmap own = launcher::studio_portrait(files, subject, 0, &t);
        std::vector<Bitmap> with;
        t.faces.push_back({part, 0});
        for (int frame = 0; frame < 8; ++frame) {
          t.faces.back().second = frame;
          with.push_back(launcher::studio_portrait(files, subject, 0, &t));
          if (frame > 1 && with.back().rgba == with[with.size() - 2].rgba) { with.pop_back(); break; }   // past its last picture
        }
        std::vector<bool> changes((size_t)136 * 188, false);
        bool any = false;
        for (const Bitmap& w : with)
          for (size_t i = 0; i < changes.size(); ++i)
            if (std::memcmp(&w.rgba[i * 4], &own.rgba[i * 4], 4) != 0) changes[i] = any = true;
        auto corner = [&](const Bitmap& w) {
          double sum = 0; int n = 0;
          for (int by = 0; by + 2 <= 188; by += 2)
            for (int bx = 0; bx + 2 <= 136; bx += 2) {
              bool in = false, solid = true; double ca[3] = {0, 0, 0}, cb[3] = {0, 0, 0};
              for (int y = by; y < by + 2; ++y)
                for (int x = bx; x < bx + 2; ++x) {
                  const size_t i = (size_t)y * 136 + (size_t)x;
                  in = in || changes[i];
                  solid = solid && w.rgba[i * 4 + 3] == 255 && disc.rgba[i * 4 + 3] == 255;
                  for (size_t k = 0; k < 3; ++k) { ca[k] += w.rgba[i * 4 + k]; cb[k] += disc.rgba[i * 4 + k]; }
                }
              if (!in || !solid) continue;
              for (size_t k = 0; k < 3; ++k) sum += std::fabs(ca[k] - cb[k]) / 4;
              n += 3;
            }
          return n ? sum / n : 1e9;
        };
        int keep = -1;
        double least = 1e9;
        const double mine = any ? corner(own) : 1e9;
        if (any) for (size_t frame = 0; frame < with.size(); ++frame) { const double e = corner(with[frame]); if (e < least) { least = e; keep = (int)frame; } }
        if (keep < 0 || least > mine - 1.0) { t.faces.pop_back(); continue; }
        t.faces.back().second = keep;
        faces += "  {" + std::to_string(subject) + ", " + std::to_string(part) + ", " + std::to_string(keep) + "},   // " + std::to_string(least).substr(0, 4) + " for " + std::to_string(mine).substr(0, 4) + "\n";
      }
      best = score();
      std::printf("  {%d, %.3ff, %.3ff, %.3ff},   // %s: %.1f apart (%.1f with the first look)\n", subject, t.gain, t.around, t.contrast, costume_file(subject, 0).substr(0, 4).c_str(), best, first);
      std::fflush(stdout);
      all_faces += faces;
      before += first; after += best; ++made;
    }
    std::printf("// %d fighters: %.1f apart on average (%.1f with one look for all)\nFACES\n%s", made, after / made, before / made, all_faces.c_str());
    return 0;
  }
  for (int subject = 0; subject < 26; ++subject) {
    if (argc > 4 && std::atoi(argv[4]) != subject) continue;
    PortraitScene scene;
    if (!portrait_scene(subject, scene)) { std::printf("     %2d: no pose\n", subject); continue; }
    if (argc > 5) {                                                       // looked at closely
      PortraitLook big = portrait_look(subject);
      big.size = std::atoi(argv[5]);
      for (int k = 6; k < argc; ++k) big.leave_out.push_back(std::atoi(argv[k]));
      const Bitmap b = launcher::studio_portrait(files, subject, 0, &big);
      std::ofstream(to + std::to_string(subject) + "_big.rgba", std::ios::binary).write((const char*)b.rgba.data(), (std::streamsize)b.rgba.size());
      std::printf("%d: %dx%d\n", subject, b.width, b.height);
      continue;
    }
    const auto t = std::chrono::steady_clock::now();
    const Bitmap b = launcher::studio_portrait(files, subject, 0);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    int solid = 0, clear = 0;
    for (size_t i = 3; i < b.rgba.size(); i += 4) { solid += b.rgba[i] == 255; clear += b.rgba[i] == 0; }
    // It fills about what the disc's does: a model drawn off the picture, or as a speck, is no portrait.
    const Bitmap disc = read_bitmap(portraits, Which::Portrait, subject, 0);
    int disc_solid = 0;
    for (size_t i = 3; i < disc.rgba.size(); i += 4) disc_solid += disc.rgba[i] == 255;
    const bool ok = b.width == 136 && b.height == 188 && solid * 2 > disc_solid && solid < disc_solid * 2 && clear > 1000;
    std::printf("%s %2d %s: %d solid (the disc's %d), %.1f apart, %.0f ms\n", ok ? "ok  " : "FAIL", subject, costume_file(subject, 0).c_str(), solid, disc_solid, ok ? apart(b, disc) : 0.0, ms);
    failed += !ok; ++made;
    std::ofstream(to + std::to_string(subject) + "_posed.rgba", std::ios::binary).write((const char*)b.rgba.data(), (std::streamsize)b.rgba.size());
    std::ofstream(to + std::to_string(subject) + "_disc.rgba", std::ios::binary).write((const char*)disc.rgba.data(), (std::streamsize)disc.rgba.size());
  }
  // As a match makes it (runtime/cosmetics/match.h): another player's Fox, dyed red whole (his costume and his blaster),
  // has a portrait that is the studio's with the skin in it: red where the disc's posed one is not.
  if (argc <= 4) {
    match::Hooks hooks;
    hooks.disc_file = files.disc_file;
    match::set_hooks(hooks);
    match::set_portrait_maker([&](const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file, int subject, int costume) {
      launcher::FighterFiles f = files;
      f.disc_file = disc_file;
      return launcher::studio_portrait(f, subject, costume);
    });
    Skin skin; skin.id = store::new_id(); skin.name = "Test"; skin.subject = 2; skin.costume = 0;
    for (const char* name : {"PlFxNr.dat", "PlFx.dat"}) {
      const DatFile f = file(name);
      const std::string n = name;
      for (const Part& p : n.size() == 8 ? scan_fighter(f, n, 0, 0) : scan_costume(f, n)) {
        Edit e; e.file = n; e.part = p.joint; e.whole = true;
        for (Rgb c : colours_of(f, p.surfaces)) e.colours.push_back({c, {255, 0, 0}});
        skin.edits.push_back(e);
      }
    }
    const match::Wearer them{match::Wearer::Other, "them"};
    match::put_player("them", {skin});
    match::wait();
    const auto door = match::picture(Which::Portrait, 2, 0, 0, them), again = match::picture(Which::Portrait, 2, 0, 0, them);
    const Bitmap plain = launcher::studio_portrait(files, 2, 0);
    int red = 0, was = 0, solid = 0;
    if (door && door->width == 136 && door->height == 188 && door->texels.size() == (size_t)136 * 188 * 2)
      for (size_t i = 0; i < (size_t)136 * 188; ++i) {
        // (RGB5A3 in the game's 4x4 tiles: a solid texel's top bit is set, then five bits a colour)
        const size_t tile = (i / 136 / 4) * (136 / 4) + (i % 136) / 4, in = (i / 136 % 4) * 4 + (i % 136) % 4;
        const uint16_t v = (uint16_t)(door->texels[(tile * 16 + in) * 2] << 8 | door->texels[(tile * 16 + in) * 2 + 1]);
        if (!(v & 0x8000)) continue;
        ++solid;
        red += (v >> 10 & 31) > 2 * std::max(v >> 5 & 31, v & 31) && (v >> 10 & 31) > 8;
        const uint8_t* q = &plain.rgba[i * 4];
        was += q[3] == 255 && q[0] > 2 * std::max(q[1], q[2]) && q[0] > 64;
      }
    const bool ok = door && door == again && solid > 8000 && red > solid / 2 && was < solid / 4;
    std::printf("%s a match's portrait of a red Fox: %d solid, %d red (%d red without the skin), made once\n", ok ? "ok  " : "FAIL", solid, red, was);
    failed += !ok;
    // A fighter whose skin changes nothing of it keeps the disc's portrait.
    Skin none; none.id = store::new_id(); none.name = "None"; none.subject = 8; none.costume = 0;
    match::put_player("them", {none});
    match::wait();
    if (match::picture(Which::Portrait, 8, 0, 0, them)) { std::printf("FAIL a skin that changes nothing made a portrait\n"); ++failed; }
  }
  // Files that aren't there give no picture and no crash.
  launcher::FighterFiles none;
  none.disc_file = [](const char*, std::vector<uint8_t>&) { return false; };
  none.dol_read = dol_read;
  if (launcher::studio_portrait(none, 8, 0)) { std::printf("FAIL no files gave a picture\n"); ++failed; }
  std::printf("%d portraits; %d failed\n", made, failed);
  return failed != 0;
}
