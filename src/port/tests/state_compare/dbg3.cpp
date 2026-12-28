// State probe: steps the launcher's replay preview over a replay the way the launcher does and
// writes what it shows each frame (ours.jsonl, ours.bin), in the form export_native.py writes the
// game's own state from a state log.
#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>
#define private public
#define protected public
#include "canvas.h"
#include "effects.h"
#include "fighter_model.h"
#include "gx_core.h"
#include "hit_detect.h"
#include "host.h"
#include "match_camera.h"
#include "replay_library.h"
#include "stage_model.h"
#undef private
#undef protected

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
std::FILE* g_bin = nullptr;
int32_t g_frame = 0;
#pragma pack(push, 1)
struct Hdr { int32_t frame; uint8_t type, a, b, c; uint32_t id; int32_t label; uint32_t n; float extra[8]; };
#pragma pack(pop)
void write_model(int type, int a, int b, int c, uint32_t id, int label, const float* extra, int nextra, const HsdModel& m) {
  Hdr h{};
  h.frame = g_frame; h.type = (uint8_t)type; h.a = (uint8_t)a; h.b = (uint8_t)b; h.c = (uint8_t)c; h.id = id; h.label = label;
  h.n = (uint32_t)m.joints().size();
  for (int i = 0; i < nextra && i < 8; ++i) h.extra[i] = extra[i];
  std::fwrite(&h, sizeof h, 1, g_bin);
  std::vector<uint32_t> out((size_t)h.n * 23);
  for (size_t i = 0; i < m.joints().size(); ++i) {
    const HsdModel::Joint& j = m.joints()[i];
    const HsdModel::Srt& s = m.pose()[i];
    uint32_t* o = out.data() + i * 23;
    o[0] = (j.flags & ~0x10u) | (j.hidden ? 0x10u : 0u);
    float f[22] = {s.rot[0], s.rot[1], s.rot[2], 0, s.scale[0], s.scale[1], s.scale[2], s.pos[0], s.pos[1], s.pos[2]};
    std::memcpy(f + 10, j.world.m, 48);
    std::memcpy(o + 1, f, 88);
  }
  std::fwrite(out.data(), 4, out.size(), g_bin);
}
std::map<const HsdModel*, int> g_labels;   // models world.draw draws: what each is
int g_draws = 0;
std::string g_drawn;
}  // namespace

// Every HsdModel::draw from the other files comes here (--wrap): the model as it stands is written.
extern "C" void __wrap__ZNK8launcher8HsdModel4drawERNS_6CanvasERKNS_6View3DE(const HsdModel* self, Canvas*, const View3D*) {
  auto it = g_labels.find(self);
  const int label = it == g_labels.end() ? -1 : it->second;
  const float* w = &self->joints()[0].world.m[0][0];
  const float extra[3] = {w[3], w[7], w[11]};
  write_model(6, 0, 0, 0, (uint32_t)g_draws, label, extra, 3, *self);
  char b[96];
  std::snprintf(b, sizeof b, "%s[%d,%.3f,%.3f,%.3f]", g_draws ? "," : "", label, w[3], w[7], w[11]);
  g_drawn += b;
  ++g_draws;
}

int main(int argc, char** argv) {
  if (argc < 5) { std::printf("usage: probe <model_files> <main.dol> <replay.slp> <out dir> [first last]\n"); return 2; }
  g_dir = std::string(argv[1]) + "/";
  if (!read_file(argv[2], g_dol)) return 1;
  const std::string out = argv[4];
  Canvas canvas;
  FighterFiles files;
  files.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); };
  files.dol_read = dol_read;
  FighterModel m; int ch=-1; for (int c = 0; c < 27; ++c) if (FighterModel::internal_kind(c) == std::atoi(argv[3])) ch = c;
  if (!m.load(canvas, files, ch, 0)) return 1;
  { uint32_t ft=0, table=0; m.data_.root_at(0,&ft); m.data_.pointer(ft+0x0C,&table);
    for (int st : {14, 0xEF, 0xF0, 0xF1, 0xF2, 0xF3, 266, 270}) { int id = m.anim_id_of(st); const uint8_t* b = id >= 0 ? m.data_.bytes(table + 0x18u*id + 0x10u, 4) : nullptr;
      std::printf("state %d anim %d flags %02x %02x %02x %02x kind %d blend %.1f\n", st, id, b?b[0]:0, b?b[1]:0, b?b[2]:0, b?b[3]:0, FighterModel::internal_kind(ch), m.motion_blend(id)); } }
  return 0;
  for (size_t k = 0; k < m.parts_.size(); ++k) std::printf("part 0x%zx -> bone %d\n", k, (int)m.parts_[k]);
  for (const char* t = argv[4]; *t; ) { int j = std::atoi(t); auto& b = m.model().joints()[j]; std::printf("j%d parent %d bind pos %.3f %.3f %.3f\n", j, b.parent, b.pos[0], b.pos[1], b.pos[2]); while (*t && *t != ',') ++t; if (*t) ++t; }
  return 0; }
