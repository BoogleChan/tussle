// One of Melee's effects, a frame at a time, as JSON for a mockup (pack.py's "effects"): the launcher's port of the game's effects
// (src/port/app/launcher/effects.cpp, particles.cpp) spawns it alone at 0, 0, 0 and every live particle is written out. The effect's
// models, if it has any, are named only: pack.py takes them from the disc. Build and use: docs/melee-mockup-tool.md, "Effects".
// The output comes from the disc: never commit it.
//   effect_frames <folder with EfCoData.dat and PlCo.dat> <effect, such as 0x442> <its number, such as a hit's damage> <seeds>
// -> {"tex": {"group/pose": [fmt, w, h, image, palette fmt, palette]}, "models": [a list for each seed], "seeds": [[frame: [particle:
//     [kind, texture, x, y, z, px, py, pz (a frame ago), size, turn, primary rgba, environment rgba, trail]]]]}
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include "host.h"
#include "effects.h"
#include "fighter_model.h"
#include "particles.h"
namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }
using namespace launcher;

int main(int argc, char** argv) {
  if (argc < 5) { std::fprintf(stderr, "usage: effect_frames <folder> <effect> <number> <seeds>\n"); return 2; }
  const std::string folder = std::string(argv[1]) + "/";
  auto read = [&](const char* name, std::vector<uint8_t>& to) {
    std::ifstream f(folder + name, std::ios::binary);
    if (!f) return false;
    to.assign(std::istreambuf_iterator<char>(f), {});
    return true;
  };
  std::vector<uint8_t> file;
  Archive a;
  uint32_t root = 0;
  ParticleBank bank;   // for the pictures' places in the file
  if (!read("EfCoData.dat", file) || !a.load(std::move(file)) || !a.root("effCommonDataTable", &root) || !bank.load(a, root, 0)) { std::fprintf(stderr, "cannot read EfCoData.dat\n"); return 1; }
  const int id = (int)std::strtol(argv[2], nullptr, 0), seeds = std::atoi(argv[4]);
  const float number = (float)std::atof(argv[3]), nowhere[3] = {0, 0, 0};
  Canvas canvas;
  FighterFiles files;
  files.disc_file = read;
  files.dol_read = [](uint32_t, void*, uint32_t) { return false; };
  EffectWorld world;
  if (!world.load(canvas, files, {})) { std::fprintf(stderr, "the effects did not load\n"); return 1; }
  std::map<std::string, std::string> tex;
  std::string out, models;
  char b[400];
  auto now = [](const uint8_t c[4], const uint8_t t[4], int remain, int count, int k) {   // getColorPrimEnv
    return count ? (uint8_t)(((t[k] << 16) + (65536 * remain / count) * (c[k] - t[k])) >> 16) : c[k];
  };
  for (int s = 0; s < seeds; ++s) {
    int frame = 1000 * s;   // the random numbers go by the frame
    world.seek(frame, 0);
    world.spawn(id, nowhere, number);
    models += s ? ",[" : "[";
    for (size_t k = 0; k < world.live_ids().size(); ++k) models += (k ? "," : "") + std::to_string(world.live_ids()[k] / 10);
    models += "]";
    const ParticleSystem& ps = world.particles();
    out += s ? ",\n[" : "[";
    for (int n = 0; n < 600; ++n) {
      world.seek(++frame, 0);
      if (!ps.particle_count() && !ps.generator_count() && !world.live_models()) break;
      out += n ? ",[" : "[";
      bool first = true;
      ps.each_particle([&](const ParticleSystem::Particle& p) {
        if (p.size < 1.1920929e-7f) return;
        std::string key;
        if (p.bank) { std::fprintf(stderr, "a particle of another file\n"); std::exit(1); }
        const ParticleBank::TexGroup* g = bank.tex_group(p.tex_group);
        if ((p.kind & 0x400) && g && p.pose < g->images.size()) {
          key = std::to_string(p.tex_group) + "/" + std::to_string(p.pose);
          size_t i = p.pal != 0xFF ? p.pal : !(p.kind & 0x10) ? p.pose : 0;
          if (i >= g->palettes.size()) i = 0;
          std::snprintf(b, sizeof b, "[%u,%u,%u,%u,%u,%u]", g->fmt, g->width, g->height, g->images[p.pose], g->tlut_fmt, g->palettes.empty() ? 0 : g->palettes[i]);
          tex[key] = b;
        }
        float at[3], was[3], size = p.size, turn = p.rotate;
        for (int k = 0; k < 3; ++k) { at[k] = p.pos[k]; was[k] = p.pos[k] - p.vel[k]; }
        if (p.appsrt) {   // a transform of its own (psDispSubAppSRT), which also turns the other way round
          const Mtx34 m = Mtx34::srt(p.appsrt->scale, p.appsrt->rot, p.appsrt->translate);
          float u[3], v[3];
          for (int r = 0; r < 3; ++r) {
            u[r] = m.m[r][0] * at[0] + m.m[r][1] * at[1] + m.m[r][2] * at[2] + m.m[r][3];
            v[r] = m.m[r][0] * was[0] + m.m[r][1] * was[1] + m.m[r][2] * was[2] + m.m[r][3];
          }
          std::memcpy(at, u, 12); std::memcpy(was, v, 12);
          size *= std::sqrt(m.m[0][0] * m.m[0][0] + m.m[1][0] * m.m[1][0] + m.m[2][0] * m.m[2][0]);
          turn = -turn;
        }
        std::snprintf(b, sizeof b, "%s[%u,\"%s\",%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f", first ? "" : ",", p.kind, key.c_str(), at[0], at[1], at[2], was[0], was[1], was[2],
                      size, turn);
        out += b;
        for (int k = 0; k < 4; ++k) out += "," + std::to_string(now(p.prim, p.prim_target, p.prim_remain, p.prim_count, k));
        for (int k = 0; k < 4; ++k) out += "," + std::to_string(now(p.env, p.env_target, p.env_remain, p.env_count, k));
        std::snprintf(b, sizeof b, ",%.3f]", p.trail);
        out += b;
        first = false;
      });
      out += "]";
    }
    out += "]";
  }
  std::printf("{\"tex\":{");
  bool first = true;
  for (auto& t : tex) { std::printf("%s\"%s\":%s", first ? "" : ",", t.first.c_str(), t.second.c_str()); first = false; }
  std::printf("},\n\"models\":[%s],\n\"seeds\":[%s]}\n", models.c_str(), out.c_str());
}
