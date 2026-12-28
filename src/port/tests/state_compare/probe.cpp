// State probe: steps the launcher's replay preview over a replay the way the launcher does and
// writes what it shows each frame (ours.jsonl, ours.bin), in the form export_native.py writes the
// game's own state from a state log.
#include <algorithm>
#include <array>
#include <chrono>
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
#include "match_hud.h"
#include "replay_library.h"
#include "stage_model.h"
#include "tag_times.h"
#undef private
#undef protected

namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }
namespace launcher { void effect_started(int link, int bank, int id); }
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
std::FILE* g_sounds = nullptr;    // SOUNDS=<file>: every sound the match plays (draws/sound_starts.py)
std::FILE* g_effects = nullptr;   // EFFECTS=<file>: every particle effect started (draws/effect_starts.py)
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

// DFF=<file> (DFF_FROM, DFF_N): the preview's own GX output for those frames written as a Dolphin
// FIFO recording (FifoDataFile's layout, as wiikit's tools/gxdump reads it), so the same tools read
// the game's recordings and the preview's: the stage, the fighters and the effects as
// Menu::draw_preview_match draws them on a 640x480 picture (no shadows, magnifiers, flash or HUD).
constexpr uint32_t kGuestRam = 0x07000000u;   // ppc::LAUNCHER_RAM_END (the preview uses past the console's 24 MB)
bool g_emit = false, g_record = true;
extern "C" void __real__ZNK8launcher8HsdModel4drawERNS_6CanvasERKNS_6View3DE(const HsdModel* self, Canvas*, const View3D*);
// GXD=<file> GXD_FRAMES=from:to:step: every draw of those frames, for draws/compare_draws.py.
#include "draws/gx_draws.h"
Gxd g_gxd;
const uint8_t* gxd_ram(uint32_t phys, uint32_t size) { return (uint64_t)phys + size <= kGuestRam ? host::ram + phys : nullptr; }
struct DffFrame { std::vector<uint8_t> fifo; std::vector<std::pair<uint32_t, std::vector<uint8_t>>> mem; };
std::vector<DffFrame> g_dff;
std::vector<uint8_t> g_ram_seen;
void dff_capture(const std::vector<uint8_t>& fifo) {
  DffFrame d;
  d.fifo = fifo;
  const uint32_t size = kGuestRam, page = 4096;
  if (g_ram_seen.size() != size) g_ram_seen.assign(size, 0);
  for (uint32_t a = 0; a < size; a += page) {
    if (std::memcmp(host::ram + a, g_ram_seen.data() + a, page) == 0) continue;
    uint32_t b = a;   // runs of changed pages, one update each
    while (b < size && std::memcmp(host::ram + b, g_ram_seen.data() + b, page) != 0) b += page;
    d.mem.emplace_back(a, std::vector<uint8_t>(host::ram + a, host::ram + b));
    std::memcpy(g_ram_seen.data() + a, host::ram + a, b - a);
    a = b - page;
  }
  if (g_dff.empty()) { size_t t = 0; for (auto& m : d.mem) t += m.second.size(); std::fprintf(stderr, "dff first frame: %zu updates, %zu bytes, ram %p\n", d.mem.size(), t, (void*)host::ram); }
  g_dff.push_back(std::move(d));
}
void dff_write(const char* path) {
  std::FILE* o = std::fopen(path, "wb");
  if (!o) return;
  // header 128, then BP (256), CP (256), XF memory (0x1000), XF registers (0x58), the frames' table, data
  const uint32_t nbp = 256, ncp = 256, nxf = 0x1000, nxr = 0x58;
  std::vector<uint8_t> body;
  auto at = [&](size_t n) { size_t p = 128 + body.size(); body.resize(body.size() + n); return p; };
  const size_t bp_off = at(nbp * 4), cp_off = at(ncp * 4), xf_off = at(nxf * 4), xr_off = at(nxr * 4);
  const size_t frames_off = at(g_dff.size() * 64);
  struct F { uint64_t data_off; uint32_t data_size; uint64_t upd_off; uint32_t upd_count; };
  std::vector<F> fs;
  for (const DffFrame& d : g_dff) {
    F f{};
    f.data_off = at(d.fifo.size()); f.data_size = (uint32_t)d.fifo.size();
    std::memcpy(body.data() + (f.data_off - 128), d.fifo.data(), d.fifo.size());
    f.upd_off = at(d.mem.size() * 24); f.upd_count = (uint32_t)d.mem.size();
    for (size_t i = 0; i < d.mem.size(); ++i) {
      const size_t data = at(d.mem[i].second.size());
      std::memcpy(body.data() + (data - 128), d.mem[i].second.data(), d.mem[i].second.size());
      uint8_t* u = body.data() + (f.upd_off - 128) + i * 24;
      const uint32_t pos = 0, addr = d.mem[i].first, size = (uint32_t)d.mem[i].second.size();
      const uint64_t doff = data;
      std::memcpy(u, &pos, 4); std::memcpy(u + 4, &addr, 4); std::memcpy(u + 8, &doff, 8); std::memcpy(u + 16, &size, 4); u[20] = 1;
    }
    fs.push_back(f);
  }
  for (size_t i = 0; i < fs.size(); ++i) {
    uint8_t* r = body.data() + (frames_off - 128) + i * 64;
    const uint32_t start = 0, end = fs[i].data_size;
    std::memcpy(r, &fs[i].data_off, 8); std::memcpy(r + 8, &fs[i].data_size, 4); std::memcpy(r + 12, &start, 4); std::memcpy(r + 16, &end, 4);
    std::memcpy(r + 20, &fs[i].upd_off, 8); std::memcpy(r + 28, &fs[i].upd_count, 4);
  }
  uint8_t h[128] = {};
  auto put32 = [&](size_t o2, uint32_t v) { std::memcpy(h + o2, &v, 4); };
  auto put64 = [&](size_t o2, uint64_t v) { std::memcpy(h + o2, &v, 8); };
  put32(0, 0x0D01F1F0); put32(4, 4); put32(8, 1);
  put64(12, bp_off); put32(20, nbp); put64(24, cp_off); put32(32, ncp); put64(36, xf_off); put32(44, nxf);
  put64(48, xr_off); put32(56, nxr); put64(60, frames_off); put32(68, (uint32_t)fs.size()); put32(72, 0);
  put64(76, 0); put32(84, 0); put32(88, kGuestRam); put32(92, 0);
  std::fwrite(h, 1, 128, o); std::fwrite(body.data(), 1, body.size(), o); std::fclose(o);
  std::fprintf(stderr, "wrote %s: %zu frames\n", path, fs.size());
}

// Every HsdModel::draw from the other files comes here (--wrap): the model as it stands is written.
extern "C" void __wrap__ZNK8launcher8HsdModel4drawERNS_6CanvasERKNS_6View3DE(const HsdModel* self, Canvas* c, const View3D* v) {
  if (g_emit) {
    // A marker before each model's draws (BP 0xFF, which the GPU leaves alone): what drew them.
    auto lb = g_labels.find(self);
    c->bp(0xFF, (uint32_t)(lb == g_labels.end() ? 0xFFFFFF : lb->second) & 0xFFFFFF);
    __real__ZNK8launcher8HsdModel4drawERNS_6CanvasERKNS_6View3DE(self, c, v);
    c->bp(0xFF, 0xFFFFFE);   // what follows is no model's (particles, trails, pictures)
  }
  if (!g_record) return;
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

void launcher::effect_started(int link, int bank, int id) { if (g_effects) std::fprintf(g_effects, "%d %d %d %d\n", (int)g_frame, link, bank, id); }

int main(int argc, char** argv) {
  if (argc < 5) { std::printf("usage: probe <model_files> <main.dol> <replay.slp> <out dir> [first last]\n"); return 2; }
  g_dir = std::string(argv[1]) + "/";
  if (!read_file(argv[2], g_dol)) return 1;
  const std::string out = argv[4];
  Canvas canvas;
  FighterFiles files;
  files.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); };
  files.dol_read = dol_read;
  replay::Frames fr;
  replay::Summary sum;
  std::string why;
  if (!replay::load_frames(argv[3], fr, &why) || !replay::summarize(argv[3], sum)) { std::printf("%s\n", why.c_str()); return 1; }
  const int32_t lo = argc > 5 ? std::atoi(argv[5]) : fr.first, hi = argc > 6 ? std::atoi(argv[6]) : fr.last;
  std::printf("stage %d, frames %d..%d\n", fr.stage, fr.first, fr.last);
  StageModel stage;
  if (!stage.load(canvas, files, fr.stage, &fr)) { std::printf("stage %d did not load\n", fr.stage); return 1; }

  struct PF { int port, follower, kind; std::unique_ptr<FighterModel> model; float box[6]; };
  std::vector<PF> fighters;
  auto external_of = [](int kind) { for (int ch = 0; ch < 27; ++ch) if (FighterModel::internal_kind(ch) == kind) return ch; return -1; };
  for (int port = 0; port < 4; ++port)
    for (int follower = 0; follower < 2; ++follower) {
      std::vector<int> kinds;
      for (const auto& f : fr.fighters[port][follower])
        if (f.have && std::find(kinds.begin(), kinds.end(), f.character) == kinds.end()) kinds.push_back(f.character);
      for (int k : kinds) {
        PF l{port, follower, k, std::make_unique<FighterModel>(), {}};
        const int ch = follower ? FighterModel::kNana : external_of(k);
        if (ch >= 0 && l.model->load(canvas, files, ch, sum.players[port].color) && l.model->camera_box(l.box)) {
          std::printf("port %d follower %d kind %d char %d colour %d: %zu joints\n", port, follower, k, ch, sum.players[port].color, l.model->model().joints().size());
          std::printf("meta port %d follower %d hold %d shield %d dyn", port, follower, l.model->item_hold_joint(), l.model->shield_joint());
          for (auto& set : l.model->dynamics().sets_) { std::printf(" |"); for (auto& nd : set.nodes) std::printf(" %d", nd.joint); }
          std::printf("\nparents port %d follower %d:", port, follower);
          for (auto& j : l.model->model().joints()) std::printf(" %d", j.parent);
          std::printf("\nparts port %d follower %d:", port, follower);
          for (int p = 0; p < 0x40; ++p) std::printf(" %d", l.model->common_bone(p));
          std::printf("\n");
          fighters.push_back(std::move(l));
        } else std::printf("no model for port %d (kind %d)\n", port + 1, k);
      }
    }
  auto lookup = [&](int port, int follower, int kind) -> FighterModel* {
    for (auto& f : fighters) if (f.port == port && f.follower == follower && f.kind == kind) return f.model.get();
    return nullptr;
  };
  // ---- the camera, as Menu::load_preview steps it
  std::vector<MatchCamera::View> views;
  MatchCamera cam;
  std::vector<int> last_action;
  auto camera_step = [&](int32_t frame) {
    {
      int subject = 0;
      for (int port = 0; port < 4; ++port)
        for (int follower = 0; follower < 2; ++follower) {
          const replay::FighterFrame* f = fr.at(port, follower, frame);
          const PF* pf = nullptr;
          for (const PF& p : fighters) if (p.port == port && p.follower == follower && (!pf || (f && p.kind == f->character))) pf = &p;
          if (!pf) continue;
          if ((size_t)subject >= last_action.size()) last_action.resize((size_t)subject + 1, -1);
          const int a = f ? f->action : -1;
          int mode = MatchCamera::kTrack;
          float x = f ? f->x : 0.0f, y = f ? f->y : 0.0f;
          if (!f || a == 0x0B) mode = MatchCamera::kOut;   // (Slippi writes no frames for one that is out)
          else if (a <= 3 || a == 0xED || a == 0x131 || a == 0x132 || ((a == 0xDD || a == 0xF1) && MatchCamera::kirby_up_throw(fr, port, follower, frame)))
          mode = MatchCamera::kFrozen;   // (the rebound, the Warp Star, Kirby's up throw)
          else if (a <= 10) mode = MatchCamera::kTop;
          else if (a == 0x0C) {
            mode = MatchCamera::kRebirth;
            cam.rebirth_place(fr, port, follower, frame, x, y);
          }
          const bool reset = a == 0x0C && last_action[(size_t)subject] != 0x0C;
          if (f || last_action[(size_t)subject] >= 0) cam.track(subject, x, y, f ? f->facing : 1.0f, pf->box, 1.0f, mode, reset);
          last_action[(size_t)subject] = a;
          ++subject;
        }
      cam.items_begin();
      if ((size_t)(frame - fr.first) < fr.items.size())
        for (const replay::ItemFrame& it : fr.items[(size_t)(frame - fr.first)]) cam.item(it.spawn, MatchCamera::item_camera_state(it.kind), it.x, it.y);
      cam.items_end();
      {
      float sx = 0, sy = 0, box[4] = {-1, 1, 1, -1};
      const bool on = stage.camera_subject(frame, sx, sy, box);
      cam.stage_subject(on, sx, sy, box);
    }
      cam.step(frame == fr.first);
      return cam.view();
    }
  };
  cam.reset(stage.camera());
  for (int32_t frame = fr.first; frame <= fr.last; ++frame) views.push_back(camera_step(frame));
  std::vector<MatchCamera::View> unshaken = views;
  EffectWorld world;
  std::vector<int> kinds;
  for (const auto& f : fighters) kinds.push_back(f.kind);
  {
    const StageCamera& sc = stage.camera();
    world.set_blast_zone(sc.blast_left + sc.centre[0], sc.blast_right + sc.centre[0], sc.blast_top + sc.centre[1], sc.blast_bottom + sc.centre[1]);
    world.set_sound_edges(sc.bottom + sc.centre[1], sc.blast_bottom + sc.centre[1]);
  }
  if (!world.load(canvas, files, kinds)) { std::printf("EfCoData.dat did not load\n"); return 1; }
  world.load_stage(canvas, stage.archive(), stage.base(), stage.id(), stage.scale(), stage.groups());
  world.set_ledges(stage.ledges());
  world.set_floors(stage.floors());
  world.set_tree_winds(stage.tree_winds());
  {
    int chars[4] = {-1, -1, -1, -1};
    stage.set_match(&fr, fr.timer, chars, nullptr);
    world.set_stage_changes(stage.bg_changes());
    world.set_stage_runs(canvas, stage.emitter_runs());
    for (const BgChange& c : stage.bg_changes()) std::printf("bg change: starts %d, picks %d at %d, old (%d) gone at %d\n", c.start, c.next, c.pick, c.prev, c.remove);
  }
  fighter_depths(fr, lookup);
  world.set_match(canvas, &fr, lookup, find_hits(fr, lookup));
  MatchHud hud;   // for its lost stocks' bursts and its tags' times; not drawn itself
  if (!hud.load(canvas, files, sum, &fr)) std::printf("IfAll did not load\n");
  world.set_hud_bursts(&hud.stock_bursts());
  if (getenv("PROBE_HITS"))   // each hit found, and what it was made of
    for (const HitEvent& h : world.hits_)
      fprintf(stderr, "[hit] frame=%d port=%d by=%d element=%d damage=%.1f item=%d state=%d exact=%d at=%.1f,%.1f\n", (int)h.frame, h.port, h.attacker, h.element, h.damage, h.item, h.item_state, h.exact ? 1 : 0, h.pos[0], h.pos[1]);
  {
    const auto quakes = world.quakes();
    if (getenv("PROBE_GUSTS")) for (const Gust& g : match_gusts()) fprintf(stderr, "[gust] frame=%d life=%d box=%d at=%.2f,%.2f,%.2f strength=%.3f fade=%.3f\n", (int)g.from, (int)g.life, g.box ? 1 : 0, g.at[0], g.at[1], g.at[2], g.strength, g.fade);
    if (getenv("PROBE_QUAKES")) for (const auto& q : quakes) fprintf(stderr, "[quake] frame=%d kind=%d\n", (int)q.first, q.second);
    const StageCamera& sc = stage.camera();
    const auto& loops = stage.loop_quakes();
    for (size_t i = 0; i < views.size() && !(quakes.empty() && loops.empty()); ++i) {
      const int32_t frame = fr.first + (int32_t)i;
      int best = 0;
      float off[2] = {0, 0};
      for (const auto& q : quakes) {
        if (q.first > frame) break;
        float o[2];
        if (q.second >= best && stage.quake(q.second, (float)(frame - q.first - 1), o)) { best = q.second; off[0] = o[0]; off[1] = o[1]; }
      }
      if (!best)
        for (const auto& q : loops)
          if (frame > q.first && frame <= q.second + 10 && stage.quake(0, (float)(frame - q.first - 1), off, true)) best = 1;
      if (!best) continue;
      MatchCamera::View& v = views[i];
      const float half_h = v.dist * std::tan(0.5f * v.fov * 0.0174532925f);
      const float span = sc.max_distance - sc.min_distance;
      const float ratio = span < 0.001f ? 0.5f : (v.dist - sc.min_distance) / span;
      const float fy = ratio * (0.6f - 1.0f) + 1.0f, fx = fy;
      const float dx = fx * (10.0f * off[0] * MatchCamera::kAspect * half_h / 320.0f);
      const float dy = fy * (10.0f * off[1] * half_h / 240.0f);
      v.eye[0] += dx; v.interest[0] += dx;
      v.eye[1] += dy; v.interest[1] += dy;
    }
  }
  // LIVE=1: the same match again as the live view has it (EffectWorld::follow_live): its events handed in a frame at a
  // time, what is drawn worked out as they come. What it draws should be what the whole match drew.
  std::unique_ptr<replay::LiveFrames> live;
  std::vector<uint8_t> stream;
  size_t fed = 0;
  std::vector<std::pair<int32_t, int>> live_shakes;
  const std::vector<std::pair<int32_t, int>> whole_shakes = std::getenv("LIVE") ? world.quakes() : live_shakes;
  int32_t live_last = fr.last;
  if (std::getenv("LIVE")) {
    std::vector<uint8_t> file;
    if (!read_file(argv[3], file) || file.size() < 15) return 1;
    const size_t raw = (size_t)file[11] << 24 | (size_t)file[12] << 16 | (size_t)file[13] << 8 | file[14];
    stream.assign(file.begin() + 15, raw ? file.begin() + 15 + (std::ptrdiff_t)std::min(raw, file.size() - 15) : file.end());
    for (auto& f : fighters) { f.model->shown_frame = f.model->dynamics_frame = f.model->visibility_frame = INT32_MIN; }
    fr = replay::Frames{};
    live = std::make_unique<replay::LiveFrames>();
    live->set_target(&fr);
    while (fed < stream.size() && !live->started()) { live->append(&stream[fed], 1); ++fed; }
    if (!world.load(canvas, files, kinds)) return 1;
    world.load_stage(canvas, stage.archive(), stage.base(), stage.id(), stage.scale(), stage.groups());
    world.set_ledges(stage.ledges());
    world.set_floors(stage.floors());
    world.set_tree_winds(stage.tree_winds());
    int chars[4] = {-1, -1, -1, -1};
    stage.set_match(&fr, fr.timer, chars, nullptr);
    world.set_stage_changes(stage.bg_changes());
    world.set_stage_runs(canvas, stage.emitter_runs());
    std::vector<EffectWorld::LiveFighter> roster;
    for (const auto& f : fighters) roster.push_back({f.port, f.follower, f.kind});
    world.set_live_match(canvas, &fr, lookup, roster, fr.items_on);
    hud.load(canvas, files, sum, &fr, true);
    world.set_hud_bursts(&hud.stock_bursts());
    cam.reset(stage.camera());
    last_action.clear();
  }
  // What each model world.draw may draw is.
  for (int b = 0; b < ParticleSystem::kBanks; ++b)
    if (world.files_[b]) for (size_t i = 0; i < world.files_[b]->descs.size(); ++i) if (world.files_[b]->descs[i].model) g_labels[world.files_[b]->descs[i].model.get()] = b * 1000 + (int)i;
  for (auto& kv : world.items_) {
    auto put = [&](const EffectWorld::ItemModel& m, int id) { if (m.model) g_labels[m.model.get()] = 200000 + kv.first * 10 + id; };
    put(kv.second.laser, 0); put(kv.second.blaster, 1); put(kv.second.illusion, 2); put(kv.second.turnip.item, 3); put(kv.second.parasol.item, 4); put(kv.second.toad.item, 5);
  }
  for (auto& kv : world.common_items_) if (kv.second.item.model) g_labels[kv.second.item.model.get()] = 100000 + kv.first;
  for (auto& kv : world.articles_) if (kv.second.model) g_labels[kv.second.model.get()] = 100000 + kv.first;   // the fighters' other articles
  if (world.entry_platform_) g_labels[world.entry_platform_.get()] = 300000;
  if (world.rebirth_platform_) g_labels[world.rebirth_platform_.get()] = 300001;
  std::printf("common item kinds with a model:");
  for (auto& kv : world.common_items_) std::printf(" %d%s", kv.first, kv.second.item.model ? "" : "(none)");
  std::printf("\nstage parts %zu, groups:", stage.parts_.size());
  for (int g : stage.groups()) std::printf(" %d", g);
  std::printf("\n");

  // Labels for the marker: the fighters 400000 + port * 10 + follower, the stage's parts 500000 + i.
  for (auto& l : fighters) g_labels[&l.model->model()] = 400000 + l.port * 10 + l.follower;
  for (size_t i = 0; i < stage.parts_.size(); ++i) if (stage.parts_[i].model) g_labels[stage.parts_[i].model.get()] = 500000 + (int)i;
  // The shadows' pictures (Menu::load_preview: 256x256 RGB565, white).
  Texture shadow_tex[4];
  {
    std::vector<uint8_t> white((size_t)256 * 256 * 2, 0xFF);
    for (Texture& t : shadow_tex) {
      const uint32_t at = canvas.upload_raw(white.data(), white.size());
      if (at) { t.addr = at; t.width = 256; t.height = 256; t.format = 4; }
    }
  }
  const char* dff_path = std::getenv("DFF");
  const int32_t dff_from = std::getenv("DFF_FROM") ? std::atoi(std::getenv("DFF_FROM")) : fr.first;
  const int dff_n = std::getenv("DFF_N") ? std::atoi(std::getenv("DFF_N")) : 10;
  if (std::getenv("GXD")) gxd_init(&g_gxd, gxd_ram, std::getenv("GXD"));
  g_bin = std::fopen((out + "/ours.bin").c_str(), "wb");
  std::FILE* jl = std::fopen((out + "/ours.jsonl").c_str(), "w");
  static char buf[1 << 16];
  double live_worst = 0, live_total = 0;
  int live_camera_off = 0;   // frames the live view's camera, stepped as the events come, is not where the whole match's is
  for (int32_t f = fr.first; f <= std::min(hi, live_last); ++f) {
    g_frame = f;
    if (!g_sounds && std::getenv("SOUNDS")) { g_sounds = std::fopen(std::getenv("SOUNDS"), "w"); world.want_sounds(g_sounds != nullptr); }
    if (!g_effects && std::getenv("EFFECTS")) g_effects = std::fopen(std::getenv("EFFECTS"), "w");
    const bool dump = f >= lo;
    if (live) {
      while (fed < stream.size() && live->finalized() < f) { const size_t n = std::min<size_t>(64, stream.size() - fed); live->append(&stream[fed], n); fed += n; }
      const auto from = std::chrono::steady_clock::now();
      if (stage.follow_live(f)) { world.renew_stage_changes(stage.bg_changes()); world.renew_stage_runs(canvas, stage.emitter_runs()); }
      world.follow_live(fr, f);
      hud.follow(f);
      {
        const MatchCamera::View now = camera_step(f), &all = unshaken[(size_t)(f - fr.first)];
        float apart = std::fabs(now.fov - all.fov);
        for (int k = 0; k < 3; ++k) apart = std::max({apart, std::fabs(now.eye[k] - all.eye[k]), std::fabs(now.interest[k] - all.interest[k])});
        if (apart > 1e-4f && ++live_camera_off <= 4) std::fprintf(stderr, "live: camera %.4f off at %d\n", apart, f);
      }
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
      live_worst = std::max(live_worst, ms); live_total += ms;
      for (const auto& q : world.live_quakes()) if (std::find(live_shakes.begin(), live_shakes.end(), q) == live_shakes.end()) live_shakes.push_back(q);
    }
    stage.update((float)(f - fr.first));
    // FODDBG=",f1,f2,...,": Fountain of Dreams' platforms (group 3's joints 1 and 2) and their
    // columns at those frames, to compare with a state log's ground objects.
    if (const char* fd = std::getenv("FODDBG"); fd && stage.column_part_ >= 0 && std::strstr(fd, ("," + std::to_string(f) + ",").c_str())) {
      for (const auto& sp : stage.parts_)
        if (sp.group == 3)
          for (int j = 1; j <= 2; ++j) { const auto& w = sp.model->joints()[(size_t)j].world; std::fprintf(stderr, "FOD f=%d plat%d world %.3f %.3f %.3f\n", f, j, w.m[0][3], w.m[1][3], w.m[2][3]); }
      for (int side = 0; side < 2; ++side) {
        if (stage.fod_[side].hidden) { std::fprintf(stderr, "FOD f=%d col%d hidden\n", f, side); continue; }
        stage.pose_column(side);
        const auto& js = stage.parts_[(size_t)stage.column_part_].model->joints();
        std::fprintf(stderr, "FOD f=%d col%d at %.1f", f, side, stage.fod_[side].at);
        for (size_t j = 0; j < js.size(); ++j) std::fprintf(stderr, " | j%zu %.3f %.3f sx %.3f sy %.3f", j, js[j].world.m[0][3], js[j].world.m[1][3], js[j].world.m[0][0], js[j].world.m[1][1]);
        std::fprintf(stderr, "\n");
      }
    }
    if (live) while (!world.seek_live(f, fr.first)) {}
    else world.seek(f, fr.first);
    if (g_sounds)
      for (const auto& p : fighters) {
        const replay::FighterFrame* ff = p.follower ? nullptr : fr.at(p.port, 0, f);
        float at[3];
        if (!p.follower) world.set_off_side(p.port, 0);
        if (ff && ff->character == p.kind && ff->action > 0x0D && p.model->camera_bone_pos(at)) world.set_off_side(p.port, EffectWorld::side_of(views[(size_t)(f - fr.first)], at));
      }
    if (g_sounds)
      for (const SoundEvent& e : world.sounds()) {
        if (e.id == 0x83D61) std::fprintf(g_sounds, "%d off%s %d\n", e.frame, e.key ? "" : "track", e.key ? (int)e.key : e.track);
        else std::fprintf(g_sounds, "%d start %d %d %d %d %d %d\n", e.frame, e.id, e.volume, e.pan, e.track, e.channel, e.pitch);
      }
    static FILE* tags = std::getenv("TAGS") ? std::fopen(std::getenv("TAGS"), "w") : nullptr;   // as draws/tag_trace.c's
    if (static bool asked = false; tags && !asked) {
      asked = true;
      for (const auto& q : world.quakes()) std::fprintf(tags, "quake %d %d\n", q.first, q.second);
    }
    if (tags) {
      const MatchCamera::View& cv = unshaken[(size_t)(f - fr.first)];
      std::fprintf(tags, "camera %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", f, cv.eye[0], cv.eye[1], cv.eye[2], cv.interest[0], cv.interest[1], cv.interest[2], cv.fov,
                   views[(size_t)(f - fr.first)].eye[0] - cv.eye[0], views[(size_t)(f - fr.first)].eye[1] - cv.eye[1]);
      for (int port = 0; port < 4; ++port) {
        const replay::FighterFrame* x = fr.at(port, 0, f);
        float sx = 0, sy = 0;
        const bool up = hud.tag_up(port, f);
        FighterModel* m = x ? lookup(port, 0, x->character) : nullptr;
        if (m && tag_place(fr, port, f, m->name_tag_height(), cam.top(), views, sx, sy)) std::fprintf(tags, "%d %d %d %.2f %.2f\n", f, port, up, sx, -sy);
      }
    }
    std::string line = "{\"f\":" + std::to_string(f) + ",\"ft\":[";
    bool firstft = true;
    for (int port = 0; port < 4; ++port)
      for (int follower = 0; follower < 2; ++follower) {
        const replay::FighterFrame* x = fr.at(port, follower, f);
        if (!x) continue;
        float on_screen[3];
        const bool shown = !(x->action <= 0x0B && !star_ko_depth(fr, port, follower, f, nullptr) && !screen_ko_place(fr, port, follower, f, on_screen)) && x->action != 0x142;
        FighterModel* m = lookup(port, follower, x->character);
        if (shown && m) pose_replay_fighter(*m, fr, port, follower, f, true);
        ColorOverlay3D ov;
        const bool has_ov = world.color_overlay(port, follower, ov);
        if (m) m->model().set_color_overlay(has_ov ? &ov : nullptr);   // as Menu::draw_preview_match
        if (!dump) continue;
        const EffectWorld::Track* t = nullptr;
        for (const auto& tr : world.tracks_) if (tr.port == port && tr.follower == follower) t = &tr;
        auto col = [&](const ColAnim& c) {
          char b[256];
          std::snprintf(b, sizeof b, "{\"id\":%d,\"on\":%d,\"con\":%d,\"col\":\"%02x%02x%02x%02x\",\"lon\":%d,\"la\":%d,\"lit\":\"%02x%02x%02x%02x\",\"rx\":%.3f,\"ryz\":%.3f}",
                        c.index(), c.playing() ? 1 : 0, c.color_on ? 1 : 0, c.color[0], c.color[1], c.color[2], c.color[3], c.light_on ? 1 : 0, c.light_alpha ? 1 : 0,
                        c.light[0], c.light[1], c.light[2], c.light[3], c.light_rot_x, c.light_rot_yz);
          return std::string(b);
        };
        std::snprintf(buf, sizeof buf, "%s{\"s\":%d,\"fol\":%d,\"kind\":%d,\"a\":%d,\"anim\":%d,\"af\":%.4f,\"pos\":[%.4f,%.4f],\"facing\":%.0f,\"shown\":%d,\"air\":%d,\"inv\":%d,\"hitlag\":%.1f,\"ov\":%d,\"ovc\":\"%02x%02x%02x%02x\",\"c1\":%s,\"c2\":%s}",
                      firstft ? "" : ",", port, follower, x->character, x->action, x->anim, x->action_frame, x->x, x->y, x->facing, shown ? 1 : 0, x->airborne ? 1 : 0, t && t->invisible ? 1 : 0, x->hitlag,
                      has_ov ? (ov.color ? 1 : 0) | (ov.light ? 2 : 0) | (ov.light_alpha ? 4 : 0) : 0, ov.rgba[0], ov.rgba[1], ov.rgba[2], ov.rgba[3],
                      t ? col(t->col[0]).c_str() : "null", t ? col(t->col[1]).c_str() : "null");
        line += buf;
        firstft = false;
        if (shown && m && !std::getenv("ITEMS_ONLY")) {   // ITEMS_ONLY=1: only what the effects draw goes to ours.bin
          const float extra[8] = {x->action_frame, x->x, x->y, 0, x->facing, 0, (float)x->anim, x->hitlag};
          write_model(1, port, follower, x->character, 0, x->action, extra, 8, m->model());
        }
      }
    line += "]";
    if (dump) {
      for (size_t i = 0; i < stage.parts_.size() && !std::getenv("ITEMS_ONLY"); ++i) {
        const auto& sp = stage.parts_[i];
        if (!sp.shown && sp.group != 3) continue;
        float ex[5] = {0, 0, 0, 0, 0};
        if (sp.model->coloverlay_.color) { ex[0] = 1; for (int k = 0; k < 4; ++k) ex[1 + k] = sp.model->coloverlay_.rgba[k]; }
        write_model(4, (int)i, sp.shown ? 1 : 0, sp.group, 0, (int)sp.model->joints().size(), ex, 5, *sp.model);
      }
      // what the effects draw (items, effect models, platforms), through the wrapped HsdModel::draw
      const MatchCamera::View& cv = views[(size_t)(f - fr.first)];
      View3D v;
      v.view = View3D::look_at(cv.eye, cv.interest);
      v.fov_y = cv.fov; v.aspect = MatchCamera::kAspect; v.near_z = 1; v.far_z = 10000;
      g_draws = 0; g_drawn.clear();
      const bool to_dff = dff_path && f >= dff_from && f < dff_from + dff_n;
      const bool emit = to_dff || (g_gxd.out && gxd_wanted(f));
      canvas.begin_frame();
      View3D fv = v;
      if (emit) {
        // As Menu::draw_preview_match: the fog's colour behind, the stage under its lights, the
        // fighters and the effects under the fighters' lights.
        v.x = 0; v.y = 0; v.w = 640; v.h = 480; v.far_z = 16384.0f;
        if (!stage.lights().empty()) v.lights = &stage.lights();
        v.fog = stage.fog();
        fv = v;
        if (!stage.fighter_lights().empty()) fv.lights = &stage.fighter_lights();
        // Fountain of Dreams' reflection first (grIzumi_801CCEA0, before the shadows as in the game):
        // the mirror's group, the fighters at low detail, the effects without fog.
        if (stage.has_reflection()) {
          if (std::getenv("REFLDBG")) {
            const float me[3] = {cv.eye[0], -cv.eye[1], cv.eye[2]}, mi[3] = {cv.interest[0], -cv.interest[1], cv.interest[2]};
            const Mtx34 mv = View3D::look_at(me, mi);
            std::fprintf(stderr, "REFL f=%d main", f);
            for (auto& r : v.view.m) for (float q : r) std::fprintf(stderr, " %.6f", q);
            std::fprintf(stderr, " mirror");
            for (auto& r : mv.m) for (float q : r) std::fprintf(stderr, " %.6f", q);
            std::fprintf(stderr, " fov %.4f\n", cv.fov);
          }
          g_emit = true; g_record = false;
          stage.draw_reflection(canvas, v, cv.eye, cv.interest, 0, 0, [&](const View3D& sv) {
            View3D rv = sv;   // the fighters and effects under the fighters' lights
            rv.lights = fv.lights;
            for (auto& l : fighters) {
              const replay::FighterFrame* x = fr.at(l.port, l.follower, f);
              if (!x || x->character != l.kind || x->action <= 0x0B || x->action == 0x142) continue;
              l.model->draw_low(canvas, rv);
            }
            View3D ev = rv;
            ev.fog = nullptr;
            world.draw(canvas, ev);
          });
          g_emit = false;
        }
        // The fighters' shadows, as Menu::draw_shadows draws them (the picture's corner, a
        // copy each; marked 600000 + port).
        static std::vector<Shadow3D> shadows;
        shadows.clear();
        float L[3];
        if (stage.shadow_light(L)) {
          constexpr int kN = 256;
          const float len = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
          if (len >= 0.001f) {
            if (len < 100.0f) for (float& q : L) q *= 100.0f / len;
            const bool flat_up = L[0] * L[0] + L[2] * L[2] <= 0.0000010000001f;
            const uint8_t grey = (uint8_t)std::clamp(stage.shadow_grey(), 0, 255);
            for (auto& l : fighters) {
              const replay::FighterFrame* x = fr.at(l.port, l.follower, f);
              if (l.follower || !x || x->character != l.kind || x->action <= 0x0A) continue;
              if (!shadow_tex[l.port]) continue;
              float at[3];
              if (!l.model->camera_bone_pos(at)) continue;
              if (std::getenv("SHADOWDBG")) std::fprintf(stderr, "SHADOW f=%d port=%d at %.4f %.4f %.4f L %.4f %.4f %.4f pos %.4f %.4f\n", f, l.port, at[0], at[1], at[2], L[0], L[1], L[2], x->x, x->y);
              const float eye[3] = {at[0] + L[0], at[1] + L[1], at[2] + L[2]};
              float box[6] = {0, 0, 0, 0, 0, 12.5f};
              l.model->camera_box(box);
              const float e = 1.2f * box[5];
              View3D sv;
              sv.x = 0; sv.y = 0; sv.w = kN; sv.h = kN;
              sv.view = View3D::look_at(eye, at, 0.0f);
              if (flat_up) { const float e2[3] = {at[0], at[1] + len, at[2]}; sv.view = View3D::look_at(e2, at, 0.0f); }
              sv.ortho = true;
              sv.left = -e; sv.right = e; sv.bottom = -e; sv.top = e;
              sv.near_z = 0.001f; sv.far_z = 5000.0f;
              canvas.rect(0, 0, kN, kN, Color(255, 255, 255));
              canvas.bp(0xFF, 600000 + l.port);
              l.model->draw_shadow(canvas, sv, grey);
              world.draw_platform_silhouette(canvas, sv, l.port, grey);
              canvas.bp(0xFF, 0xFFFFFE);
              const Color white(255, 255, 255);
              canvas.rect(0, 0, kN, 2, white); canvas.rect(0, kN - 4, kN, kN, white);
              canvas.rect(0, 0, 2, kN, white); canvas.rect(kN - 4, 0, kN, kN, white);
              canvas.copy_picture(0, 0, kN, kN, shadow_tex[l.port], true);
              Shadow3D sh;
              sh.image = shadow_tex[l.port];
              sh.from[0] = x->x; sh.from[1] = x->y;
              Mtx34 prj;
              for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) prj.m[r][k] = 0.0f;
              prj.m[0][0] = 0.45f / e; prj.m[0][3] = 0.5f;
              prj.m[1][1] = -0.45f / e; prj.m[1][3] = 0.5f;
              prj.m[2][3] = 1.0f;
              sh.project = prj * sv.view;
              shadows.push_back(sh);
            }
          }
        }
        if (!shadows.empty()) v.shadows = &shadows;
        if (const Fog3D* fog = v.fog) canvas.rect(0, 0, 640, 480, Color(fog->color[0], fog->color[1], fog->color[2]));
        g_emit = true; g_record = false;
        // In the launcher's order (draw_preview_match).
        auto draw_fighters = [&](uint8_t passes, bool outlined = false) {
          fv.passes = passes;
          for (auto& l : fighters) {
            const replay::FighterFrame* x = fr.at(l.port, l.follower, f);
            if (!x || x->character != l.kind || x->action <= 0x0B || x->action == 0x142) continue;
            if (l.model->outlined() == outlined) l.model->draw(canvas, fv);
          }
        };
        stage.draw(canvas, v, StageModel::When::BeforeFighters);
        draw_fighters(View3D::kEveryPass, true);
        world.draw_outlined_items(canvas, fv);
        draw_fighters(View3D::kSolid | View3D::kCutOut);
        world.draw_solid(canvas, fv);
        stage.draw(canvas, v, StageModel::When::AfterFighters);
        draw_fighters(View3D::kClear);
        g_record = true;
        world.draw_rest(canvas, fv);
        world.draw_hud(canvas, hud.view(fv.x, fv.y, fv.w, fv.h));
        g_record = false;
        stage.draw(canvas, v, StageModel::When::Front);
        g_record = true;
      } else {
        world.draw(canvas, v);
      }
      g_emit = false;
      gx::g_fifo.clear();
      canvas.end_frame(Color(0, 0, 0));
      if (to_dff) dff_capture(gx::g_fifo);
      if (g_gxd.out && emit) { gxd_begin(&g_gxd, f); gxd_feed(&g_gxd, gx::g_fifo.data(), gx::g_fifo.size()); }
      gx::g_fifo.clear();
      line += ",\"drawn\":[" + g_drawn + "],\"ef\":[";
      for (size_t i = 0; i < world.live_.size(); ++i) {
        const EffectWorld::Instance& in = world.live_[i];
        std::snprintf(buf, sizeof buf, "%s{\"gfx\":%d,\"par\":%d,\"t\":%.2f,\"life\":%d,\"pos\":[%.3f,%.3f,%.3f],\"att\":%d}", i ? "," : "", in.gfx, in.parent, in.time, in.lifetime, in.pos[0], in.pos[1], in.pos[2], in.attach);
        line += buf;
      }
      line += "],\"it\":[";
      if ((size_t)(f - fr.first) < fr.items.size()) {
        const auto& its = fr.items[(size_t)(f - fr.first)];
        for (size_t i = 0; i < its.size(); ++i) {
          std::snprintf(buf, sizeof buf, "%s{\"kind\":%d,\"st\":%d,\"sp\":%u,\"pos\":[%.4f,%.4f],\"vel\":[%.4f,%.4f],\"facing\":%.0f,\"own\":%d}", i ? "," : "", its[i].kind, its[i].state, its[i].spawn, its[i].x, its[i].y, its[i].vx, its[i].vy, its[i].facing, its[i].owner);
          line += buf;
        }
      }
      line += "]";
      std::map<std::string, int> pt, gen;
      world.ps_.each_particle([&](const ParticleSystem::Particle& p) { char k[32]; std::snprintf(k, sizeof k, "%d:%d", p.bank, p.tex_group); ++pt[k]; });
      for (const ParticleSystem::Generator* g = world.ps_.gens_; g; g = g->next) { char k[48]; std::snprintf(k, sizeof k, "%d:%d:%d", g->bank, g->tex_group, g->type); ++gen[k]; }
      auto put_map = [&](const char* name, const std::map<std::string, int>& m) {
        line += std::string(",\"") + name + "\":{";
        bool first = true;
        for (auto& kv : m) { line += (first ? "\"" : ",\"") + kv.first + "\":" + std::to_string(kv.second); first = false; }
        line += "}";
      };
      put_map("pt", pt); put_map("gen", gen);
      const MatchCamera::View& u = unshaken[(size_t)(f - fr.first)];
      std::snprintf(buf, sizeof buf, ",\"cam\":[%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.3f],\"camq\":[%.5f,%.5f,%.5f,%.5f,%.5f,%.5f]", u.interest[0], u.interest[1], u.interest[2], u.eye[0], u.eye[1], u.eye[2], u.fov,
                    cv.interest[0], cv.interest[1], cv.interest[2], cv.eye[0], cv.eye[1], cv.eye[2]);
      line += buf;
      uint8_t fl[4];
      if (world.flash(fl)) { std::snprintf(buf, sizeof buf, ",\"flash\":\"%02x%02x%02x%02x\"", fl[0], fl[1], fl[2], fl[3]); line += buf; }
      line += "}\n";
      std::fputs(line.c_str(), jl);
    }
  }
  if (live) {
    std::fprintf(stderr, "live: camera off on %d frames\n", live_camera_off);
    size_t missing = 0, extra = 0;
    for (const auto& q : whole_shakes) if (q.first <= std::min(hi, live_last) && std::find(live_shakes.begin(), live_shakes.end(), q) == live_shakes.end()) { ++missing; std::fprintf(stderr, "live: no shake %d at %d\n", q.second, q.first); }
    for (const auto& q : live_shakes) if (std::find(whole_shakes.begin(), whole_shakes.end(), q) == whole_shakes.end()) { ++extra; std::fprintf(stderr, "live: a shake %d at %d too many\n", q.second, q.first); }
    std::fprintf(stderr, "live: %zu shakes, %zu missing, %zu too many; working out a frame: %.3f ms on average, %.2f ms at most\n", live_shakes.size(), missing, extra,
                 live_total / std::max(1, (int)(std::min(hi, live_last) - fr.first + 1)), live_worst);
  }
  std::fclose(jl);
  std::fclose(g_bin);
  if (dff_path) dff_write(dff_path);
  if (g_gxd.out) std::fclose(g_gxd.out);
  return 0;
}
