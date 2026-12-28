// The logging player's state log: see state_log.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "state_log.h"
#include "host.h"
#include <algorithm>
#include <iterator>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace slippi::state_log {
namespace {
// Melee NTSC 1.02 (GALE01_symbols.txt).
constexpr uint32_t kBss = 0x804316C0, kBssEnd = 0x804D36A0;        // .bss
constexpr uint32_t kSdata = 0x804D36A0, kSdataEnd = 0x804D63A0;    // .sdata (seed, ...)
constexpr uint32_t kSbss = 0x804D63A0, kSbssEnd = 0x804D79CC;      // .sbss
constexpr uint32_t kPlayerSlots = 0x80453080, kPlayerSlotSize = 0xE90;   // player_slots: +0xB0 the fighter GObj, +0xB4 its follower
constexpr uint32_t kGObjLibInitData = 0x804CE380;                  // +0: the number of p_links
constexpr uint32_t kGObjPLinkHead = 0x804D782C;                    // HSD_GObj** by p_link
constexpr uint32_t kGObjJObjKind = 0x804D7849, kGObjCameraKind = 0x804D784B;   // obj_kind values
constexpr uint32_t kParticleLists = 0x804D0908;                   // hsd_804D0908: HSD_Particle*[16] by link
constexpr uint32_t kGeneratorList = 0x804D78FC;                   // hsd_804D78FC: HSD_Generator*
constexpr uint32_t kFighterSize = 0x23EC, kItemSize = 0xFCC, kOtherUserData = 0x400;
constexpr uint32_t kParticleSize = 0x98, kGeneratorSize = 0x80, kAppSrtSize = 0x90;
constexpr uint32_t kCObjSize = 0x100, kWObjSize = 0x50;
constexpr uint32_t kSubjectTail = 0x804D6468, kSubjectSize = 0x6C;   // cm_804D6468: the last CmSubject; ->prev (+4) walks them
constexpr int kMaxJoints = 1024, kMaxGObjs = 4096, kMaxParticles = 8192;
// Left out of the static data (written as zeros): sound and other buffers that change every frame and
// say nothing about the match (half of a first log was these). [start, end).
constexpr uint32_t kNoise[][2] = {
    {0x80433C64, 0x80441064},   // lbl_80433C64$1963 (0xD400): a buffer refilled every frame
    {0x80441064, 0x80452C64},   // lbl_80441064$1964 (0x11C00): likewise
    {0x804A8D78, 0x804AC938},   // the AX stacks, aux buffers, command list, output buffers, profile
    {0x804B09A0, 0x804C07E0},   // __AXStudio, __AXPB, __AXITD, __AXUpdates, __AXVPB
    {0x804C2C64, 0x804C4064},   // hsd_SynthSFXNodes
    {0x804C45A0, 0x804C62A0},   // AXDriver buffers
    {0x804C6340, 0x804CE340},   // HSD_DevCom_804C6330_bufs
};

std::FILE* g_file = nullptr;
std::vector<char> g_buffer;
int64_t g_frames = 0;
uint64_t g_bytes[16] = {}, g_total = 0;
struct Cached { std::vector<uint8_t> data; int64_t seen = -1; };
std::unordered_map<uint64_t, Cached> g_cache;
std::vector<uint8_t> g_scratch;

bool guest_ptr(uint32_t a) { return a >= 0x80000000u && a < 0x81800000u && (a & 3) == 0; }
uint32_t rd32(uint32_t a) {
  const uint8_t* p = host::try_ptr(a, 4);
  return p ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3] : 0;
}
uint8_t rd8(uint32_t a) { const uint8_t* p = host::try_ptr(a, 1); return p ? *p : 0; }
uint16_t rd16(uint32_t a) { const uint8_t* p = host::try_ptr(a, 2); return p ? (uint16_t)(p[0] << 8 | p[1]) : 0; }

void put(const void* p, size_t n) { std::fwrite(p, 1, n, g_file); g_total += n; }
void put8(uint8_t v) { put(&v, 1); }
void put32(uint32_t v) { put(&v, 4); }   // little-endian on x64

// One block: the bytes that changed since this key's last frame.
void block(Kind kind, uint32_t key, uint32_t aux, const uint8_t* data, uint32_t size) {
  if (!g_file) return;
  const uint64_t id = (uint64_t)kind << 32 | key;
  Cached& c = g_cache[id];
  const uint64_t before = g_total;
  put8('B'); put8(kind); put32(key); put32(aux); put32(size);
  if (c.data.size() != size) {
    put32(0); put32(size); put(data, size);
    c.data.assign(data, data + size);
  } else {
    const uint8_t* old = c.data.data();
    uint32_t i = 0;
    while (i < size) {
      // Skip what is the same, 32 bytes at a time while it can.
      while (i + 32 <= size && std::memcmp(old + i, data + i, 32) == 0) i += 32;
      while (i < size && old[i] == data[i]) ++i;
      if (i >= size) break;
      // A run of changes; gaps of up to 8 equal bytes are kept in it.
      uint32_t end = i + 1, same = 0;
      while (end < size && same <= 8) { same = old[end] == data[end] ? same + 1 : 0; ++end; }
      end -= same;
      put32(i); put32(end - i); put(data + i, end - i);
      i = end;
    }
    std::memcpy(c.data.data(), data, size);
  }
  put32(0xFFFFFFFFu);
  c.seen = g_frames;
  g_bytes[kind & 15] += g_total - before;
}
void block_ram(Kind kind, uint32_t key, uint32_t aux, uint32_t addr, uint32_t size) {
  const uint8_t* p = host::try_ptr(addr, size);
  if (p) block(kind, key, aux, p, size);
}
std::vector<uint8_t> g_static;
void static_section(uint32_t start, uint32_t end) {
  const uint8_t* p = host::try_ptr(start, end - start);
  if (!p) return;
  g_static.assign(p, p + (end - start));
  for (const auto& r : kNoise) {
    const uint32_t a = std::max(r[0], start), b = std::min(r[1], end);
    if (a < b) std::memset(g_static.data() + (a - start), 0, b - a);
  }
  block(kStatic, start, 0, g_static.data(), (uint32_t)g_static.size());
}

// A GObj's joint tree, depth first (child, then next): per joint its address, flags, SRT and matrix.
void joints(uint32_t gobj, uint32_t root) {
  g_scratch.clear();
  std::vector<uint32_t> stack{root};
  std::unordered_set<uint32_t> visited;
  int n = 0;
  while (!stack.empty() && n < kMaxJoints) {
    const uint32_t j = stack.back();
    stack.pop_back();
    if (!guest_ptr(j) || !visited.insert(j).second) continue;
    const uint8_t* p = host::try_ptr(j, 0x88);
    if (!p) continue;
    ++n;
    const size_t at = g_scratch.size();
    g_scratch.resize(at + 0x60);
    uint8_t* o = g_scratch.data() + at;
    o[0] = (uint8_t)(j >> 24); o[1] = (uint8_t)(j >> 16); o[2] = (uint8_t)(j >> 8); o[3] = (uint8_t)j;
    std::memcpy(o + 4, p + 0x14, 4);       // flags
    std::memcpy(o + 8, p + 0x1C, 0x28);    // rotate (quaternion), scale, translate
    std::memcpy(o + 0x30, p + 0x44, 0x30); // world matrix
    const uint32_t next = rd32(j + 0x08), child = rd32(j + 0x10);
    if (guest_ptr(next)) stack.push_back(next);
    if (guest_ptr(child)) stack.push_back(child);
  }
  if (!g_scratch.empty()) block(kJoints, gobj, root, g_scratch.data(), (uint32_t)g_scratch.size());
}
}  // namespace

bool open(const std::string& path, const std::string& replay) {
  close();
  g_file = std::fopen(path.c_str(), "wb");
  if (!g_file) { host::log("state log: cannot write %s", path.c_str()); return false; }
  g_buffer.resize(4u << 20);
  std::setvbuf(g_file, g_buffer.data(), _IOFBF, g_buffer.size());
  char when[32];
  const std::time_t now = std::time(nullptr);
  std::strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", std::localtime(&now));
  std::string header = "format=1\ngame=GALE01 1.02\nreplay=" + replay + "\nwritten=" + when +
                       "\npoint=frame bookend (after the frame's game logic, before it is drawn)\n";
  put("MLSTATE1", 8);
  put32((uint32_t)header.size());
  put(header.data(), header.size());
  g_cache.clear();
  g_frames = 0;
  std::memset(g_bytes, 0, sizeof g_bytes);
  host::log("state log: writing %s", path.c_str());
  return true;
}

bool enabled() { return g_file != nullptr; }

void frame(int32_t frame) {
  if (!g_file) return;
  put8('F'); put32((uint32_t)frame);
  // The globals.
  static_section(kBss, kBssEnd);
  static_section(kSdata, kSdataEnd);
  static_section(kSbss, kSbssEnd);
  // The fighters' GObjs, from the player slots: their user data is a whole Fighter.
  std::unordered_set<uint32_t> fighters;
  for (uint32_t s = 0; s < 6; ++s)
    for (uint32_t k = 0; k < 2; ++k) {
      const uint32_t g = rd32(kPlayerSlots + s * kPlayerSlotSize + 0xB0 + 4 * k);
      if (guest_ptr(g)) fighters.insert(g);
    }
  // Every GObj, p_link by p_link.
  const uint8_t jobj_kind = rd8(kGObjJObjKind), camera_kind = rd8(kGObjCameraKind);
  const uint32_t heads = rd32(kGObjPLinkHead);
  const int links = std::min<int>(rd8(kGObjLibInitData), 64);
  int count = 0;
  for (int l = 0; guest_ptr(heads) && l < links; ++l) {
    std::unordered_set<uint32_t> visited;
    for (uint32_t g = rd32(heads + 4 * l); guest_ptr(g) && count < kMaxGObjs && visited.insert(g).second; g = rd32(g + 0x08)) {
      ++count;
      const uint16_t classifier = rd16(g);
      const uint8_t p_link = rd8(g + 2), obj_kind = rd8(g + 6);
      block_ram(kGObj, g, (uint32_t)classifier | (uint32_t)p_link << 16 | (uint32_t)obj_kind << 24, g, 0x38);
      const uint32_t obj = rd32(g + 0x28), user = rd32(g + 0x2C);
      if (guest_ptr(user)) {
        const uint32_t size = fighters.count(g) ? kFighterSize : p_link == 9 ? kItemSize : kOtherUserData;
        block_ram(kUserData, g, user, user, size);
      }
      if (!guest_ptr(obj)) continue;
      if (obj_kind == jobj_kind) joints(g, obj);
      else if (obj_kind == camera_kind) {
        block_ram(kCObj, obj, g, obj, kCObjSize);
        // The eye and interest objects (and whatever else the first pointers lead to).
        for (uint32_t off = 0x24; off <= 0x30; off += 4) {
          const uint32_t w = rd32(obj + off);
          if (guest_ptr(w)) block_ram(kWObj, w, obj, w, kWObjSize);
        }
      }
    }
  }
  // Particles, by link, then the generators, then the AppSRTs either uses.
  std::unordered_set<uint32_t> srts;
  int particles = 0;
  for (uint32_t link = 0; link < 16; ++link) {
    std::unordered_set<uint32_t> visited;
    for (uint32_t p = rd32(kParticleLists + 4 * link); guest_ptr(p) && particles < kMaxParticles && visited.insert(p).second; p = rd32(p)) {
      ++particles;
      block_ram(kParticle, p, link, p, kParticleSize);
      const uint32_t srt = rd32(p + 0x8C);
      if (guest_ptr(srt)) srts.insert(srt);
    }
  }
  {
    std::unordered_set<uint32_t> visited;
    int gens = 0;
    for (uint32_t gen = rd32(kGeneratorList); guest_ptr(gen) && gens < kMaxParticles && visited.insert(gen).second; gen = rd32(gen)) {
      ++gens;
      block_ram(kGenerator, gen, 0, gen, kGeneratorSize);
      const uint32_t srt = rd32(gen + 0x54);
      if (guest_ptr(srt)) srts.insert(srt);
    }
  }
  for (uint32_t srt : srts) block_ram(kAppSrt, srt, 0, srt, kAppSrtSize);
  // The camera's subjects, last to first as Camera_8002958C walks them.
  {
    std::unordered_set<uint32_t> visited;
    for (uint32_t c = rd32(kSubjectTail); guest_ptr(c) && visited.size() < 256 && visited.insert(c).second; c = rd32(c + 4))
      block_ram(kSubject, c, 0, c, kSubjectSize);
  }
  put8('E');
  // What it finds, now and then: a check that the lists it walks are the right ones.
  if (g_frames % 3600 == 0)
    host::log("state log: frame %d: %d GObjs on %d p_links (%zu fighters), %d particles", frame, count, links, fighters.size(), particles);
  // Forget what was not seen this frame: the next time that key turns up it is written whole.
  for (auto it = g_cache.begin(); it != g_cache.end();) it = it->second.seen == g_frames ? std::next(it) : g_cache.erase(it);
  ++g_frames;
}

void close() {
  if (!g_file) return;
  put8('X');
  std::fclose(g_file);
  g_file = nullptr;
  host::log("state log: %lld frames, %.1f MB (static %.1f, gobjs %.1f, user data %.1f, joints %.1f, particles %.1f, cameras %.1f)",
            (long long)g_frames, g_total / 1048576.0, g_bytes[kStatic] / 1048576.0, g_bytes[kGObj] / 1048576.0,
            g_bytes[kUserData] / 1048576.0, g_bytes[kJoints] / 1048576.0,
            (g_bytes[kParticle] + g_bytes[kGenerator] + g_bytes[kAppSrt]) / 1048576.0, (g_bytes[kCObj] + g_bytes[kWObj]) / 1048576.0);
  g_cache.clear();
  g_buffer.clear();
  g_buffer.shrink_to_fit();
}
}  // namespace slippi::state_log
