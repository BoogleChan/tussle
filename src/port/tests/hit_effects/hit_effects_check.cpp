// The replay preview's hit effects, checked against a replay and the disc's files (the folder
// extract_model_files.bat fills, and the build's main.dol): prints every hit find_hits finds
// (where, what element, whether a hitbox touched a hurtbox or a fallback placed it), steps the
// effect world over the whole replay checking that jumping to a frame gives what stepping to it
// gave, and renders the effects of one hit, a frame per picture, with a small software GX
// (gxmini.cpp: no lighting, texture map 0 only) into PPM files: hit_00.ppm (the frame before)
// onwards, looked at from in front.
//
// With "render" it draws the fighters and their effects instead, `count` frames from `frame`,
// the camera on a port's fighter (its cape or tail swinging as the preview steps it): render_000.ppm onwards (the specials: the Reflector, Fire Fox,
// the blaster and its lasers, the sword trail...). "events" lists where each port's specials are.
//
// Not part of the CMake build. On Linux, from port/:
//   g++ -std=c++17 -O2 -Itests/hit_effects/stub -Iapp/launcher -Iruntime/hle -Iruntime/gx -Ithird_party
//     tests/hit_effects/hit_effects_check.cpp tests/hit_effects/gxmini.cpp app/launcher/canvas.cpp
//     app/launcher/hsd_model.cpp app/launcher/hsd_anim.cpp app/launcher/fighter_model.cpp app/launcher/fighter_dynamics.cpp
//     app/launcher/stadium_screen.cpp app/launcher/stage_model.cpp app/launcher/menu_art.cpp
//     app/launcher/particles.cpp app/launcher/effects.cpp app/launcher/effects_fighters.cpp app/launcher/effects_articles.cpp
//     app/launcher/effects_colanim.cpp app/launcher/col_anim.cpp app/launcher/hit_detect.cpp
//     runtime/hle/replay_library.cpp runtime/gx/gx_texture.cpp -o hit_effects_check
//   (one command)
//   ./hit_effects_check <model_files folder> <main.dol> <replay.slp> [hit index] [output folder]
//   ./hit_effects_check <model_files folder> <main.dol> <replay.slp> events
//   ./hit_effects_check <model_files folder> <main.dol> <replay.slp> render <frame> <count> <port> [output folder]
//     (CAM=x,y,distance puts the camera there instead of on the port's fighter)
//   ./hit_effects_check <model_files folder> <main.dol> <replay.slp> parts   (each fighter's Fighter_Part -> joint table)
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "canvas.h"
#include "effects.h"
#include "fighter_model.h"
#include "gx_core.h"
#include "gxmini.h"
#include "hit_detect.h"
#include "host.h"
#include "replay_library.h"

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
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) {
      std::memcpy(dst, b + off + (addr - a), size);
      return true;
    }
  }
  return false;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: %s <model_files folder> <main.dol> <replay.slp> [hit index] [output folder]\n", argv[0]);
    return 2;
  }
  g_dir = std::string(argv[1]) + "/";
  if (!read_file(argv[2], g_dol)) { std::printf("cannot read %s\n", argv[2]); return 1; }
  const char* replay = argv[3];
  const std::string mode = argc > 4 ? argv[4] : "";
  const bool render = mode == "render", events = mode == "events";
  const int which = argc > 4 && !render && !events ? std::atoi(argv[4]) : 0;
  const std::string out_dir = render ? (argc > 8 ? argv[8] : ".") : argc > 5 ? argv[5] : ".";
  int failed = 0;

  Canvas canvas;
  FighterFiles files;
  files.disc_file = [](const char* name, std::vector<uint8_t>& out) { return read_file(g_dir + name, out); };
  files.dol_read = dol_read;
  replay::Frames fr;
  replay::Summary sum;
  std::string why;
  if (!replay::load_frames(replay, fr, &why) || !replay::summarize(replay, sum)) { std::printf("%s: %s\n", replay, why.c_str()); return 1; }
  std::printf("stage %d, frames %d..%d\n", fr.stage, fr.first, fr.last);

  // The fighters, as the preview loads them.
  struct Loaded { int port, follower, kind; std::unique_ptr<FighterModel> model; };
  std::vector<Loaded> fighters;
  auto external_of = [](int kind) { for (int ch = 0; ch < 27; ++ch) if (FighterModel::internal_kind(ch) == kind) return ch; return -1; };
  for (int port = 0; port < 4; ++port)
    for (int follower = 0; follower < 2; ++follower) {
      std::vector<int> kinds;
      for (const auto& f : fr.fighters[port][follower])
        if (f.have && std::find(kinds.begin(), kinds.end(), f.character) == kinds.end()) kinds.push_back(f.character);
      for (int k : kinds) {
        Loaded l{port, follower, k, std::make_unique<FighterModel>()};
        if (l.model->load(canvas, files, follower ? FighterModel::kNana : external_of(k), sum.players[port].color)) fighters.push_back(std::move(l));
        else std::printf("no model for port %d (kind %d)\n", port + 1, k);
      }
    }
  auto lookup = [&](int port, int follower, int kind) -> FighterModel* {
    for (auto& f : fighters) if (f.port == port && f.follower == follower && f.kind == kind) return f.model.get();
    return nullptr;
  };

  if (mode == "parts") {   // each fighter's common parts (Fighter_Part -> model joint) and the bones the game adds
    for (auto& l : fighters) {
      std::printf("kind %d parts", l.kind);
      for (int p = 0; p < 0x60; ++p) std::printf(" %d:%d", p, l.model->common_bone(p));
      std::printf(" added");
      for (uint8_t a : l.model->added_bones()) std::printf(" %d", a);
      std::printf("\n");
    }
    return 0;
  }
  // ---- the hits
  const std::vector<HitEvent> hits = find_hits(fr, lookup);
  int exact = 0;
  for (size_t i = 0; i < hits.size(); ++i) {
    const HitEvent& h = hits[i];
    exact += h.exact;
    if (render || events) continue;
    std::printf("%3zu frame %6d  P%d hit by P%d  element %2d  severity %d  %5.1f%%  knockback %6.1f  at (%7.2f %7.2f %6.2f)  %s\n", i, h.frame,
                h.port + 1, h.attacker + 1, h.element, h.severity, h.damage, h.knockback, h.pos[0], h.pos[1], h.pos[2],
                h.exact ? "hitbox" : "fallback");
  }
  std::printf("%zu hits, %d placed by a hitbox touching a hurtbox\n", hits.size(), exact);

  // ---- where each port's specials are (action state runs)
  if (events) {
    for (int port = 0; port < 4; ++port) {
      int last = -1;
      int32_t since = 0;
      for (int32_t f = fr.first; f <= fr.last + 1; ++f) {
        const replay::FighterFrame* x = f <= fr.last ? fr.at(port, 0, f) : nullptr;
        const int a = x ? x->action : -1;
        if (a != last) {
          if (last >= 341) std::printf("P%d kind %d action %d frames %d..%d\n", port + 1, fr.at(port, 0, since)->character, last, since, f - 1);
          last = a;
          since = f;
        }
      }
    }
    return 0;
  }

  EffectWorld world;
  std::vector<int> kinds;
  for (const auto& f : fighters) kinds.push_back(f.kind);
  if (!world.load(canvas, files, kinds)) { std::printf("EfCoData.dat did not load\n"); return 1; }
  world.set_match(canvas, &fr, lookup, hits);

  if (render) {
    const int32_t start = argc > 5 ? std::atoi(argv[5]) : fr.first;
    const int count = argc > 6 ? std::atoi(argv[6]) : 30;
    const int port = argc > 7 ? std::atoi(argv[7]) - 1 : 0;
    GxMini gx;
    gx.ram = host::ram;
    for (int i = 0; i < count; ++i) {
      const int32_t f = start + i;
      world.seek(f, fr.first);
      const replay::FighterFrame* me = fr.at(port, 0, f);
      const float cx = me ? me->x : 0, cy = me ? me->y + 8 : 0;
      View3D v;
      float ex = cx, ey = cy, ez = 70;
      if (const char* cam = std::getenv("CAM")) std::sscanf(cam, "%f,%f,%f", &ex, &ey, &ez);   // CAM=x,y,distance
      const float eye[3] = {ex, ey, ez}, at[3] = {ex, ey, 0};
      v.view = View3D::look_at(eye, at);
      v.fov_y = 30; v.aspect = 4.0f / 3.0f; v.near_z = 1; v.far_z = 1000;
      canvas.begin_frame();
      for (auto& l : fighters) {
        const replay::FighterFrame* x = fr.at(l.port, l.follower, f);
        if (!x || x->action <= 0x0B || x->character != l.kind) continue;
        pose_replay_fighter(*l.model, fr, l.port, l.follower, f, true);
        l.model->draw(canvas, v);
      }
      world.draw(canvas, v);
      gx::g_fifo.clear();
      canvas.end_frame(Color(0, 0, 0));
      gx.clear(0.05f, 0.05f, 0.12f);
      gx.run(gx::g_fifo);
      char name[40];
      std::snprintf(name, sizeof name, "/render_%03d.ppm", i);
      gx.save_ppm((out_dir + name).c_str());
      std::printf("frame %d: action %d af %.1f, %d effect models, %zu particles, %d items, %d trails\n", f, me ? me->action : -1,
                  me ? me->action_frame : 0.0f, world.live_models(), world.particles().particle_count(), world.items_drawn(), world.trails_drawn());
      if (std::getenv("IDS")) { for (int id : world.live_ids()) std::printf(" %d/%d", id / 10, id % 10); std::printf("\n"); }
    }
    return 0;
  }

  // ---- stepping, then jumping: the same particles and effect models either way
  struct Snap { size_t n; double sum; int models; };
  auto snap = [&]() {
    Snap s{0, 0, world.live_models()};
    world.particles().each_particle([&](const ParticleSystem::Particle& p) { ++s.n; s.sum += p.pos[0] * 1.3 + p.pos[1] * 0.7 + p.size; });
    return s;
  };
  std::vector<Snap> stepped;
  size_t peak = 0;
  int peak_models = 0;
  for (int32_t f = fr.first; f <= fr.last; ++f) {
    world.seek(f, fr.first);
    stepped.push_back(snap());
    peak = std::max(peak, stepped.back().n);
    peak_models = std::max(peak_models, stepped.back().models);
  }
  std::printf("most effect models at once: %d\n", peak_models);
  std::mt19937 rng(5);
  int differ = 0;
  for (int i = 0; i < 200; ++i) {
    const int32_t f = fr.first + (int32_t)(rng() % (uint32_t)(fr.last - fr.first + 1));
    world.seek(f, fr.first);
    const Snap s = snap(), t = stepped[(size_t)(f - fr.first)];
    if (s.n != t.n || std::fabs(s.sum - t.sum) > 1e-3 || s.models != t.models) ++differ;
  }
  std::printf("most particles at once: %zu; jumps that differ from stepping: %d of 200\n", peak, differ);
  if (differ) ++failed;

  // ---- one hit, frame by frame
  if (!hits.empty()) {
    const HitEvent& h = hits[(size_t)std::clamp(which, 0, (int)hits.size() - 1)];
    GxMini gx;
    gx.ram = host::ram;
    for (int32_t f = h.frame - 1; f <= h.frame + 20; ++f) {
      world.seek(f, fr.first);
      View3D v;
      const float eye[3] = {h.pos[0], h.pos[1], h.pos[2] + 60}, at[3] = {h.pos[0], h.pos[1], h.pos[2]};
      v.view = View3D::look_at(eye, at);
      v.fov_y = 30; v.aspect = 4.0f / 3.0f; v.near_z = 1; v.far_z = 1000;
      canvas.begin_frame();
      world.draw(canvas, v);
      gx::g_fifo.clear();
      canvas.end_frame(Color(0, 0, 0));
      gx.clear(0.05f, 0.05f, 0.12f);
      gx.run(gx::g_fifo);
      char name[32];
      std::snprintf(name, sizeof name, "/hit_%02d.ppm", f - h.frame + 1);
      gx.save_ppm((out_dir + name).c_str());
    }
    std::printf("hit %d (frame %d) drawn into %s/hit_*.ppm\n", which, h.frame, out_dir.c_str());
  }
  return failed ? 1 : 0;
}
