#include <chrono>
#include <string>
#include "test_env.h"
// GX command processor: FIFO -> register state -> captured frames.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "gx_core.h"
#include "render_options.h"   // clean_replay_active() reads its live switch, Linux too
#include "host.h"
#include "input_timing.h"
#include "sim_work.h"
#include "audio.h"
#include "slippi_online.h"
#include "gx_osd.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <immintrin.h>
#include <mutex>
#include <new>
#include <thread>
#include <vector>
#include <unordered_map>
#include "frame_table.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>   // SetThreadPriority (gx_thread_main)
#endif

namespace gx {
static bool picture_held(uint8_t major, uint8_t minor);   // the held picture (hold_picture, below)

const XfBlock& zero_xf_block() { static const XfBlock zero{}; return zero; }

namespace {
static void draw_osd(bool lines);   // the ping display (gx_osd.h), at the game's display copy
thread_local bool g_drawing_osd = false;   // its commands are running: their textures are gx_osd's own pictures

// Display latency test (gx_core.h set_latency_test). The state is the presenter's only; the pads are
// the ones the game read for the frame being finished, so the first changed frame is the one that
// input produced.
std::atomic<bool> g_latency_test{false};
std::atomic<int> g_presented_fill{-1};
std::atomic<uint32_t> g_capture_picture{0}, g_capture_own{0};   // set_display_capture
int latency_test_fill() {
  static int fill = -1;
  static uint16_t held_before = 0;
  if (!g_latency_test.load(std::memory_order_relaxed)) { fill = -1; held_before = 0; return -1; }
  host::PadState pads[4]{};
  host::input_last_pads(pads);
  uint16_t held = 0, x_held = 0;
  for (const host::PadState& pad : pads) {
    held |= pad.button;
    if (pad.button & 0x0400) x_held |= pad.button;   // X
  }
  const uint16_t pressed = held & ~held_before;
  held_before = held;
  if ((x_held & 0x0004) && (pressed & 0x0004)) fill = fill == 0 ? 1 : 0;   // D-pad Down: black, then flip
  else if ((x_held & 0x0008) && (pressed & 0x0008)) fill = -1;            // D-pad Up: the picture again
  return fill;
}

BPMemory g_bp;
CPMemory g_cp;
uint64_t g_cp_generation = 1;   // bumped whenever a CP register changes: cached vertex formats stay valid until then
XFMemory g_xf;
uint8_t g_tmem[1024 * 1024];
uint64_t g_tmem_generation = 1;
// One per write_fifo_bytes call (a native pipe flush). The native game is stopped while a batch is
// parsed, so memory a texture reads cannot change between two draws of one batch.
uint64_t g_fifo_batch = 1;
uint32_t g_bp_mask = 0xFFFFFF;
int32_t g_tev_colors[4][4], g_tev_kcolors[4][4];
Backend* g_backend = nullptr;
Frame g_frame;
TextureSnapshotCache g_texture_snapshots;
uint64_t g_frame_sequence = 0;
size_t g_partial_mark = 0;
void apply_pending_resize();   // the GX thread's (resize_backend)
// The XF block draws are given (record_draw): made anew after any write to XF matrix or light memory,
// and with each frame (the frame's pool is emptied when it is handed over).
bool g_xf_dirty = true;
const XfBlock* g_xf_block = nullptr;
uint64_t g_xf_block_frame = ~0ull;   // commands in g_frame when the renderer last saw it (Backend::submit_partial)
bool g_discontinuity = false;   // simulation thread only, like the rest of this file's state
bool g_hard_cut = false;        // the pending discontinuity includes one that was not an online rollback
std::vector<uint8_t> g_buf;
size_t g_buf_pos = 0;   // parsed prefix of g_buf
// Bytes the pending (incomplete) command at g_buf_pos needs before it can parse. The game writes the
// FIFO a few bytes at a time, so retrying a large vertex primitive on every write was quadratic.
size_t g_parse_need = 0;
inline size_t incomplete(size_t need) { g_parse_need = need; return 0; }
// Draw identity bookkeeping (reset per frame).
uint32_t g_dl_addr = 0, g_dl_draw_ordinal = 0, g_dl_call_ordinal = 0;
bool g_merge_next_primitive = false;
// The per-frame tables below are emptied at every frame end and refilled with about as many keys
// (one per display list call, immediate draw kind and drawn PObj, ~1500 a frame), so they take their
// nodes from a pool (frame_table.h). Only the simulation thread touches them.
FramePool g_frame_table_pool;
FrameTable<uint32_t, uint32_t> g_dl_calls = frame_table<FrameTable<uint32_t, uint32_t>>(g_frame_table_pool);        // display list address -> calls this frame
FrameTable<uint64_t, uint32_t> g_immediate_draws = frame_table<FrameTable<uint64_t, uint32_t>>(g_frame_table_pool);  // (tex0, count, prim) -> ordinal this frame
uint64_t g_commands = 0, g_draws = 0, g_vertices = 0;
uint64_t g_dl_draws = 0, g_dl_vertices = 0;   // the part of g_draws / g_vertices that came from display lists
uint32_t g_efb_copies = 0;

inline uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
inline uint32_t be16(const uint8_t* p) { return ((uint32_t)p[0] << 8) | p[1]; }

// ---------------- vertex attribute description ----------------
struct AttrDesc {
  uint32_t type;      // 0 none, 1 direct, 2 index8, 3 index16
  uint32_t format;    // component format
  uint32_t count;     // elements flag
  uint32_t frac;
  uint32_t array;     // CP array index for indexed
};

struct VertexDesc {
  bool posmtx;
  bool texmtx[8];
  AttrDesc pos, nrm, col[2], tex[8];
  uint32_t nrm_index3;
  uint32_t size;      // bytes per vertex in the stream
};

uint32_t comp_bytes(uint32_t format) { static const uint32_t b[] = {1, 1, 2, 2, 4, 4, 4, 4}; return b[format & 7]; }

VertexDesc build_desc(uint32_t fmt) {
  VertexDesc d{};
  uint32_t lo = g_cp.vcd_lo(), hi = g_cp.vcd_hi();
  uint32_t a = g_cp.vat_a(fmt), b = g_cp.vat_b(fmt), c = g_cp.vat_c(fmt);
  d.posmtx = lo & 1;
  for (int i = 0; i < 8; ++i) d.texmtx[i] = (lo >> (1 + i)) & 1;
  d.pos = {bits(lo, 9, 2), bits(a, 1, 3), bits(a, 0, 1), bits(a, 4, 5), 0};
  d.nrm = {bits(lo, 11, 2), bits(a, 10, 3), bits(a, 9, 1), 0, 1};
  d.nrm_index3 = bits(a, 31, 1);
  d.col[0] = {bits(lo, 13, 2), bits(a, 14, 3), bits(a, 13, 1), 0, 2};
  d.col[1] = {bits(lo, 15, 2), bits(a, 18, 3), bits(a, 17, 1), 0, 3};
  d.tex[0] = {bits(hi, 0, 2), bits(a, 22, 3), bits(a, 21, 1), bits(a, 25, 5), 4};
  d.tex[1] = {bits(hi, 2, 2), bits(b, 1, 3), bits(b, 0, 1), bits(b, 4, 5), 5};
  d.tex[2] = {bits(hi, 4, 2), bits(b, 10, 3), bits(b, 9, 1), bits(b, 13, 5), 6};
  d.tex[3] = {bits(hi, 6, 2), bits(b, 19, 3), bits(b, 18, 1), bits(b, 22, 5), 7};
  d.tex[4] = {bits(hi, 8, 2), bits(b, 28, 3), bits(b, 27, 1), bits(c, 0, 5), 8};
  d.tex[5] = {bits(hi, 10, 2), bits(c, 6, 3), bits(c, 5, 1), bits(c, 9, 5), 9};
  d.tex[6] = {bits(hi, 12, 2), bits(c, 15, 3), bits(c, 14, 1), bits(c, 18, 5), 10};
  d.tex[7] = {bits(hi, 14, 2), bits(c, 24, 3), bits(c, 23, 1), bits(c, 27, 5), 11};
  uint32_t size = 0;
  if (d.posmtx) size += 1;
  for (int i = 0; i < 8; ++i) if (d.texmtx[i]) size += 1;
  auto attr = [&](const AttrDesc& x, uint32_t direct) {
    if (x.type == 1) size += direct; else if (x.type == 2) size += 1; else if (x.type == 3) size += 2;
  };
  attr(d.pos, comp_bytes(d.pos.format) * (d.pos.count ? 3 : 2));
  if (d.nrm.type == 1) size += comp_bytes(d.nrm.format) * (d.nrm.count ? 9 : 3);
  else if (d.nrm.type == 2) size += (d.nrm.count && d.nrm_index3) ? 3 : 1;
  else if (d.nrm.type == 3) size += (d.nrm.count && d.nrm_index3) ? 6 : 2;
  static const uint32_t csize[] = {2, 3, 4, 2, 3, 4, 4, 4};
  for (int i = 0; i < 2; ++i) attr(d.col[i], csize[d.col[i].format]);
  for (int i = 0; i < 8; ++i) attr(d.tex[i], comp_bytes(d.tex[i].format) * (d.tex[i].count ? 2 : 1));
  d.size = size;
  return d;
}

// 2^-frac for the 5-bit vertex fraction field. The values are exact powers of two, identical to
// std::ldexp(1.0f, -frac), which cost a C library call for every component of every vertex.
constexpr float kFracScale[32] = {
    1.0f, 0x1p-1f, 0x1p-2f, 0x1p-3f, 0x1p-4f, 0x1p-5f, 0x1p-6f, 0x1p-7f, 0x1p-8f, 0x1p-9f, 0x1p-10f, 0x1p-11f,
    0x1p-12f, 0x1p-13f, 0x1p-14f, 0x1p-15f, 0x1p-16f, 0x1p-17f, 0x1p-18f, 0x1p-19f, 0x1p-20f, 0x1p-21f, 0x1p-22f,
    0x1p-23f, 0x1p-24f, 0x1p-25f, 0x1p-26f, 0x1p-27f, 0x1p-28f, 0x1p-29f, 0x1p-30f, 0x1p-31f};
inline float read_component(const uint8_t* p, uint32_t format, uint32_t frac) {
  const float scale = kFracScale[frac & 31];
  switch (format) {
    case 0: return (float)p[0] * scale;
    case 1: return (float)(int8_t)p[0] * scale;
    case 2: return (float)(uint16_t)be16(p) * scale;
    case 3: return (float)(int16_t)be16(p) * scale;
    default: { uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return f; }
  }
}

void read_color(const uint8_t* p, uint32_t format, uint8_t out[4]) {
  switch (format) {
    case 0: { uint32_t v = be16(p); out[0] = (uint8_t)((v >> 11) * 255 / 31); out[1] = (uint8_t)(((v >> 5) & 63) * 255 / 63); out[2] = (uint8_t)((v & 31) * 255 / 31); out[3] = 255; break; }
    case 1: out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; out[3] = 255; break;
    case 2: out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; out[3] = 255; break;
    case 3: { uint32_t v = be16(p); out[0] = (uint8_t)(((v >> 12) & 15) * 17); out[1] = (uint8_t)(((v >> 8) & 15) * 17); out[2] = (uint8_t)(((v >> 4) & 15) * 17); out[3] = (uint8_t)((v & 15) * 17); break; }
    case 4: { uint32_t v = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
      out[0] = (uint8_t)(((v >> 18) & 63) * 255 / 63); out[1] = (uint8_t)(((v >> 12) & 63) * 255 / 63); out[2] = (uint8_t)(((v >> 6) & 63) * 255 / 63); out[3] = (uint8_t)((v & 63) * 255 / 63); break; }
    default: out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; out[3] = p[3]; break;
  }
}

const uint8_t* array_ptr(uint32_t array, uint32_t index) {
  uint32_t base = g_cp.array_base(array), stride = g_cp.array_stride(array);
  return host::ptr(0x80000000u | ((base + stride * index) & 0x3FFFFFFFu));
}

// One vertex array resolved once per decode call: its host base and how many bytes follow it in the
// region it lives in. Every indexed attribute of every vertex used to go through array_ptr (two
// register reads and an out-of-line host::ptr range check each, ~47,000 calls a frame in a match).
// An index inside the region reads base + stride * index directly; anything else takes array_ptr,
// which wraps and fails exactly as before, so the bytes read are the same either way.
// The view keeps the array's base register too: an index outside the region is resolved the way
// array_ptr resolves it, from the registers as they were when the draw was parsed.
struct ArrayView { const uint8_t* base = nullptr; uint64_t avail = 0; uint32_t stride = 0, array = 0, base_reg = 0; };
ArrayView array_view(uint32_t array) {
  ArrayView v;
  v.array = array;
  v.stride = g_cp.array_stride(array);
  v.base_reg = g_cp.array_base(array);
  const uint32_t off = v.base_reg & 0x3FFFFFFFu;
  if (const uint8_t* p = host::try_ptr(0x80000000u | off, 1)) {
    v.base = p;
    if (p >= host::ram && p < host::ram + host::ram_size) v.avail = (uint64_t)(host::ram + host::ram_size - p);
    else v.base = nullptr;
  }
  return v;
}
inline const uint8_t* array_at(const ArrayView& v, uint32_t index, uint32_t bytes) {
  const uint64_t at = (uint64_t)v.stride * index;
  if (v.base && at + bytes <= v.avail) return v.base + at;
  return host::ptr(0x80000000u | ((v.base_reg + v.stride * index) & 0x3FFFFFFFu));   // array_ptr's arithmetic
}

// Everything a decode reads besides the vertex bytes and the arrays' contents, taken when the draw
// is parsed: the format, the matrix indices a vertex without its own takes from the CP registers,
// and where each array lives.
struct DecodeState {
  VertexDesc d;
  uint32_t mia, mib;
  ArrayView pos_view, nrm_view, col_view[2], tex_view[8];
};
DecodeState capture_decode(const VertexDesc& d) {
  DecodeState s;
  s.d = d;
  s.mia = g_cp.matrix_index_a(); s.mib = g_cp.matrix_index_b();
  if (d.pos.type >= 2) s.pos_view = array_view(d.pos.array);
  if (d.nrm.type >= 2) s.nrm_view = array_view(1);
  for (int i = 0; i < 2; ++i) if (d.col[i].type >= 2) s.col_view[i] = array_view(d.col[i].array);
  for (int i = 0; i < 8; ++i) if (d.tex[i].type >= 2) s.tex_view[i] = array_view(d.tex[i].array);
  return s;
}

// The components mask of format `d`: which attributes its vertices carry (not their values).
uint32_t vertex_components(const VertexDesc& d) {
  uint32_t components = 0;
  if (d.posmtx) components |= VB_HAS_POSMTXIDX;
  for (int i = 0; i < 8; ++i) if (d.texmtx[i]) components |= VB_HAS_TEXMTXIDX0 << i;
  if (d.nrm.type) components |= VB_HAS_NRM0;
  for (int i = 0; i < 2; ++i) if (d.col[i].type) components |= i ? VB_HAS_COL1 : VB_HAS_COL0;
  for (int i = 0; i < 8; ++i) if (d.tex[i].type) components |= VB_HAS_UV0 << i;
  return components;
}

// Decodes `count` vertices from `src` into `outv` (value-initialised storage). Reads only `s`, `src`
// and the arrays' memory, so it gives the same vertices on any thread.
void decode_run(const DecodeState& s, const uint8_t* src, uint32_t count, Vertex* outv) {
  const VertexDesc& d = s.d;
  const uint32_t mia = s.mia, mib = s.mib;
  const ArrayView &pos_view = s.pos_view, &nrm_view = s.nrm_view;
  const ArrayView* col_view = s.col_view;
  const ArrayView* tex_view = s.tex_view;
  static const uint32_t csize[] = {2, 3, 4, 2, 3, 4, 4, 4};
  const uint32_t pos_bytes = comp_bytes(d.pos.format) * (d.pos.count ? 3 : 2);
  const uint32_t nrm_bytes = comp_bytes(d.nrm.format) * 3;
  // Everything that depends only on the format is worked out once per call: the matrix indices a
  // vertex without its own takes from the CP registers, and the texture coordinate sets that are
  // present. Vertices are decoded straight into the frame's storage (value-initialised, as
  // `Vertex out{}` was), not built on the stack and copied in.
  uint8_t default_texmtx[8];
  for (int i = 0; i < 8; ++i)
    default_texmtx[i] = (uint8_t)(i < 4 ? bits(mia, 6 + 6 * i, 6) : bits(mib, 6 * (i - 4), 6));
  struct TexSet { int index; uint32_t n, cb, bytes; };
  TexSet tex_sets[8];
  int tex_count = 0;
  for (int i = 0; i < 8; ++i) {
    if (!d.tex[i].type) continue;
    const uint32_t n = d.tex[i].count ? 2 : 1, cb = comp_bytes(d.tex[i].format);
    tex_sets[tex_count++] = {i, n, cb, cb * n};
  }
  const uint32_t pos_n = d.pos.count ? 3 : 2, pos_cb = comp_bytes(d.pos.format);
  const uint32_t nrm_cb = comp_bytes(d.nrm.format);
  const uint32_t nrm_frac = d.nrm.format == 1 ? 6 : d.nrm.format == 3 ? 14 : d.nrm.format == 0 ? 7 : d.nrm.format == 2 ? 15 : 0;
  const uint32_t nrm_direct = nrm_cb * 3 * (d.nrm.count ? 3 : 1);
  const uint32_t nrm_skip8 = (d.nrm.count && d.nrm_index3) ? 3 : 1, nrm_skip16 = (d.nrm.count && d.nrm_index3) ? 6 : 2;
  // The frame's storage is not zeroed on resize (VertexVector): every field a format leaves out
  // stays zero, as before, from here.
  std::memset((void*)outv, 0, (size_t)count * sizeof(Vertex));
  for (uint32_t v = 0; v < count; ++v) {
    Vertex& out = outv[v];
    const uint8_t* p = src + (size_t)v * d.size;
    // matrix indices
    if (d.posmtx) out.posmtx = *p++;
    else out.posmtx = (uint8_t)(mia & 63);
    for (int i = 0; i < 8; ++i) out.texmtx[i] = d.texmtx[i] ? *p++ : default_texmtx[i];
    auto fetch = [&](const AttrDesc& x, const ArrayView& view, uint32_t direct_size) -> const uint8_t* {
      const uint8_t* q = nullptr;
      if (x.type == 1) { q = p; p += direct_size; }
      else if (x.type == 2) { q = array_at(view, *p, direct_size); p += 1; }
      else if (x.type == 3) { q = array_at(view, be16(p), direct_size); p += 2; }
      return q;
    };
    // position
    {
      const uint8_t* q = fetch(d.pos, pos_view, pos_bytes);
      if (q) for (uint32_t k = 0; k < pos_n; ++k) out.pos[k] = read_component(q + k * pos_cb, d.pos.format, d.pos.frac);
    }
    // normal (first vector only; binormal/tangent ignored for now)
    if (d.nrm.type) {
      const uint8_t* q = nullptr;
      if (d.nrm.type == 1) { q = p; p += nrm_direct; }
      else if (d.nrm.type == 2) { q = array_at(nrm_view, *p, nrm_bytes); p += nrm_skip8; }
      else { q = array_at(nrm_view, be16(p), nrm_bytes); p += nrm_skip16; }
      if (q) for (int k = 0; k < 3; ++k) out.nrm[k] = read_component(q + k * nrm_cb, d.nrm.format, nrm_frac);
    }
    // colors
    for (int i = 0; i < 2; ++i) {
      if (!d.col[i].type) { continue; }
      const uint8_t* q = fetch(d.col[i], col_view[i], csize[d.col[i].format]);
      uint8_t* dst = i ? out.col1 : out.col0;
      // The format alone decides the alpha (read_color: 255 for the formats without one), as in
      // Dolphin's vertex loader. The declared count (RGB or RGBA) does not: forcing 255 when it
      // said RGB drew Animelee's character select name bars, an RGBA format with zero alpha
      // declared RGB, as solid black over the bottom of the first two rows of icons.
      if (q) read_color(q, d.col[i].format, dst);
    }
    // texcoords
    for (int t = 0; t < tex_count; ++t) {
      const TexSet& set = tex_sets[t];
      const AttrDesc& x = d.tex[set.index];
      const uint8_t* q = fetch(x, tex_view[set.index], set.bytes);
      if (q) for (uint32_t k = 0; k < set.n; ++k) out.uv[set.index][k] = read_component(q + k * set.cb, x.format, x.frac);
    }
  }
}

// Decodes `count` vertices of format `fmt` from `src` into the frame. Returns components mask.
// The vertex format of each of the eight formats, worked out once per CP register change instead of
// for every primitive (Animelee CE: 13,000 primitives a frame).
struct FormatCache { uint64_t generation = 0; VertexDesc desc; DecodeState state; uint32_t components = 0; };
FormatCache g_format_cache[8];
const FormatCache& format_for(uint32_t fmt) {
  FormatCache& c = g_format_cache[fmt & 7];
  if (c.generation != g_cp_generation) {
    c.desc = build_desc(fmt);
    c.state = capture_decode(c.desc);
    c.components = vertex_components(c.desc);
    c.generation = g_cp_generation;
  }
  return c;
}

uint32_t decode_vertices(const FormatCache& f, const uint8_t* src, uint32_t count) {
  const size_t base = g_frame.vertices.size();
  g_frame.vertices.resize(base + count);
  decode_run(f.state, src, count, g_frame.vertices.data() + base);
  return f.components;
}

// ---------------- draw snapshot ----------------
void snapshot_textures(DrawCall& dc) {
  host::SimCostScope cost(host::SIM_SNAPSHOT);
  uint32_t stages = g_bp.numtevstages() + 1;
  for (uint32_t s = 0; s < stages; ++s) {
    if (!g_bp.order_enable(s)) continue;
    int map = g_bp.order_texmap(s);
    TextureRef& t = dc.textures[map];
    if (t.used) continue;
    t.used = true;
    uint32_t i0 = g_bp.teximage0(map);
    t.width = (i0 & 0x3FF) + 1;
    t.height = ((i0 >> 10) & 0x3FF) + 1;
    t.format = (i0 >> 20) & 0xF;
    t.addr = (g_bp.teximage3(map) & 0xFFFFFF) << 5;
    uint32_t tl = g_bp.textlut(map);
    t.tlut_addr = (tl & 0x3FF) << 9;
    t.tlut_format = (tl >> 10) & 3;
    t.mode0 = g_bp.texmode0(map);
    t.mode1 = g_bp.texmode1(map);
    uint32_t min_filter = (t.mode0 >> 5) & 7;
    // GX low two filter bits select mip filtering; high bit selects minification.
    bool use_mips = (min_filter & 3) != 0;
    uint32_t max_lod = (t.mode1 >> 8) & 0xFF;
    t.mip_levels = texture_mip_count(t.width, t.height, use_mips ? ((max_lod + 15) / 16) + 1 : 1);
  }
  // Indirect stages reference textures too.
  uint32_t ind = g_bp.numindstages();
  for (uint32_t i = 0; i < ind; ++i) {
    int map = bits(g_bp.iref(), 6 * i, 3);
    TextureRef& t = dc.textures[map];
    if (t.used) continue;
    t.used = true;
    uint32_t i0 = g_bp.teximage0(map);
    t.width = (i0 & 0x3FF) + 1; t.height = ((i0 >> 10) & 0x3FF) + 1; t.format = (i0 >> 20) & 0xF;
    t.addr = (g_bp.teximage3(map) & 0xFFFFFF) << 5;
    uint32_t tl = g_bp.textlut(map);
    t.tlut_addr = (tl & 0x3FF) << 9; t.tlut_format = (tl >> 10) & 3;
    t.mode0 = g_bp.texmode0(map); t.mode1 = g_bp.texmode1(map);
    t.mip_levels = 1;
  }
  for (TextureRef& t : dc.textures) {
    if (!t.used) continue;
    if (g_drawing_osd && (t.data = osd::line_texels(t.addr))) continue;
    uint32_t total = texture_chain_bytes(t.width, t.height, t.format, t.mip_levels);
    uint32_t palette_bytes = t.format == 8 ? 32 : t.format == 9 ? 512 : t.format == 10 ? 32768 : 0;
    const uint8_t* texels = host::try_ptr(t.addr, total);
    uint32_t readable = total;
    if (!texels && host::try_ptr(t.addr, 1)) {
      // The texture starts in RAM but runs past its end: a mod's stage code left a 1024x1024 RGBA8
      // texture set at 0140DEC0 (0.8.83 report, Akaneia). The console's GPU reads whatever lies
      // there; the part inside RAM is used and the rest reads as zero, instead of stopping the game.
      uint32_t lo = 1, hi = total;
      while (lo < hi) { uint32_t mid = lo + (hi - lo + 1) / 2; if (host::try_ptr(t.addr, mid)) lo = mid; else hi = mid - 1; }
      readable = lo;
      static thread_local std::vector<uint8_t> padded;
      padded.assign(total, 0);
      std::memcpy(padded.data(), host::try_ptr(t.addr, readable), readable);
      texels = padded.data();
      static bool logged = false;
      if (!logged) { logged = true; host::log("gx: texture %08X+%X runs past RAM; the last %X bytes read as zero", t.addr, total, total - readable); }
    }
    if (!texels || t.tlut_addr > sizeof g_tmem || palette_bytes > sizeof g_tmem - t.tlut_addr)
      host::die("GX texture range invalid: %08X+%X, palette %X+%X", t.addr, total, t.tlut_addr, palette_bytes);
    // The write versions come from the recompiled game's stores and the HLE DMA paths. The Source Port's
    // game is native code: its stores and its disc reads mark nothing, so a version there proves nothing
    // and a texture at an address seen before (a menu file loaded again over another one) kept the old
    // snapshot (Special Melee's Lightning Melee row drew blank, 2026-12-18). Version 0 makes the cache
    // compare the bytes every time instead.
    const uint64_t source_version = host::native_retrace ? 0 : ppc::watch_ram_range(t.addr & 0x3FFFFFFFu, readable);
    t.data = g_texture_snapshots.capture(texels, total, g_tmem + t.tlut_addr,
                                         palette_bytes, source_version,
                                         palette_bytes ? g_tmem_generation : 0);
    // MELEE_TEST_TEXSNAP_VERIFY=1 (tests): the snapshot a draw uses must equal the texels in memory.
    // A difference means memory changed without a write version (a host write that was not marked).
    static const bool verify = [] { const char* v = host::test_env::getenv("MELEE_TEST_TEXSNAP_VERIFY"); return v && *v == '1'; }();
    if (verify && t.data && (t.data->image.size() != total || std::memcmp(t.data->image.data(), texels, total) != 0)) {
      static uint32_t reported = 0;
      static uint64_t stale = 0;
      ++stale;
      if (reported < 40) {
        ++reported;
        host::log("texsnap: STALE snapshot for the texture at %08X (%u bytes, %ux%u format %u), %llu so far",
                  t.addr, total, (unsigned)t.width, (unsigned)t.height, (unsigned)t.format, (unsigned long long)stale);
      }
    }
  }
}

void record_draw(uint32_t primitive, uint32_t first, uint32_t count, uint32_t components) {
  // Lines, points (quads moved out by the vertex shader) and triangles are never merged together.
  auto kind_of = [](uint32_t p) { return p == 0xA8 || p == 0xB0 ? 1 : p == 0xB8 ? 2 : 0; };
  const int kind = kind_of(primitive);
  if (g_merge_next_primitive && !g_frame.commands.empty() &&
      g_frame.commands.back().kind == FrameCommand::Draw) {
    DrawCall& previous = g_frame.draws[g_frame.commands.back().index];
    if (kind == kind_of(previous.primitive) && previous.first_vertex + previous.vertex_count == first &&
        previous.components == components &&
        previous.first_segment + previous.segment_count == g_frame.segments.size()) {
      g_frame.segments.push_back({first, count, primitive});
      previous.vertex_count += count;
      ++previous.segment_count;
      ++g_draws;
      g_vertices += count;
      if (g_dl_addr) { ++g_dl_draws; g_dl_vertices += count; }
      return;
    }
  }
  // Timed from here: a primitive merged above costs less than reading the clock twice (Animelee CE
  // sends 13,000 a frame).
  host::SimCostScope record_cost(host::SIM_RECORD);
  // Built on the stack (hot in cache), then moved in: filling the vector element directly measured
  // worse, because each field write lands in cold memory instead of one sequential copy.
  DrawCall dc{DrawCall::SkipInit{}};
  dc.primitive = primitive;
  dc.first_vertex = first;
  dc.vertex_count = count;
  dc.first_segment = (uint32_t)g_frame.segments.size();
  dc.segment_count = 1;
  dc.components = components;
  dc.bp = g_bp;
  if (primitive == 0xB8) dc.bp.reg[0] &= ~(3u << 14);   // GX culls triangles only: a point's square is never culled
  std::memcpy(dc.xf_regs, &g_xf.raw[0x1000], sizeof dc.xf_regs);
  // The XF matrices and lights: a new block only after a write to them since the last draw's.
  if (g_xf_dirty || !g_xf_block || g_xf_block_frame != g_frame_sequence) {
    XfBlock* b = g_frame.xf_blocks.add();
    std::memcpy(b->posMatrices, g_xf.posMatrices, sizeof b->posMatrices);
    std::memcpy(b->normalMatrices, g_xf.normalMatrices, sizeof b->normalMatrices);
    std::memcpy(b->postMatrices, g_xf.postMatrices, sizeof b->postMatrices);
    std::memcpy(b->lights, g_xf.lights, sizeof b->lights);
    g_xf_block = b; g_xf_block_frame = g_frame_sequence; g_xf_dirty = false;
  }
  dc.xfm = g_xf_block;
  dc.matrix_index_a = g_cp.matrix_index_a();
  dc.matrix_index_b = g_cp.matrix_index_b();
  std::memcpy(dc.tev_colors, g_tev_colors, sizeof g_tev_colors);
  std::memcpy(dc.tev_kcolors, g_tev_kcolors, sizeof g_tev_kcolors);
  snapshot_textures(dc);
  if (g_dl_addr) {
    dc.identity = hash_bytes(&g_dl_addr, 4) ^ ((uint64_t)g_dl_call_ordinal << 40) ^ ((uint64_t)g_dl_draw_ordinal << 20) ^ 1;
    ++g_dl_draw_ordinal;
  } else {
    uint64_t k = ((uint64_t)dc.textures[0].addr << 32) ^ ((uint64_t)count << 8) ^ primitive;
    uint32_t ordinal = g_immediate_draws[k]++;
    dc.identity = hash_bytes(&k, 8) ^ ((uint64_t)ordinal << 44) ^ 2;
  }
  g_frame.draws.push_back(std::move(dc));
  g_frame.segments.push_back({first, count, primitive});
  g_frame.commands.push_back({FrameCommand::Draw, (uint32_t)g_frame.draws.size() - 1});
  ++g_draws;
  g_vertices += count;
  if (g_dl_addr) { ++g_dl_draws; g_dl_vertices += count; }
  // Every 256 commands the renderer may start on what is there (Backend::submit_partial).
  if (g_backend && g_frame.commands.size() >= g_partial_mark + 256) {
    g_partial_mark = g_frame.commands.size();
    uint32_t major = 0, minor = 0, match_frame = 0;
    host::current_scene(&major, &minor, &match_frame);
    g_frame.scene_major = (uint8_t)major; g_frame.scene_minor = (uint8_t)minor;
    host::perf::Scope submit_cost(host::perf::Stage::Submit);
    g_backend->submit_partial(g_frame);
  }
}

// ---------------- BP side effects ----------------
void bp_write(uint32_t value) {
  uint8_t r = (uint8_t)(value >> 24);
  uint32_t v = value & 0xFFFFFF;
  if (r == BP_BP_MASK) { g_bp_mask = v; return; }
  uint32_t masked = (g_bp.reg[r] & ~g_bp_mask) | (v & g_bp_mask);
  g_bp_mask = 0xFFFFFF;
  g_bp.reg[r] = masked;
  if (r >= BP_TEV_COLOR_RA && r <= BP_TEV_COLOR_RA + 7) {
    // TEV color/konst registers share BP slots; the type bit selects the destination at write time.
    int idx = (r - BP_TEV_COLOR_RA) / 2;
    bool bg = r & 1;
    int32_t (*dst)[4] = (masked & (1 << 23)) ? g_tev_kcolors : g_tev_colors;
    if (bg) { dst[idx][2] = sbits(masked, 0, 11); dst[idx][1] = sbits(masked, 12, 11); }
    else { dst[idx][0] = sbits(masked, 0, 11); dst[idx][3] = sbits(masked, 12, 11); }
    return;
  }
  switch (r) {
    case BP_SETDRAWDONE:
      if (masked & 2) host::set_pe_finish_pending();
      break;
    case BP_PE_TOKEN_INT_ID:
      host::set_pe_token_pending((uint16_t)masked);
      break;
    case BP_LOADTLUT1: {
      uint32_t tmem_addr = (masked & 0x3FF) << 9;
      uint32_t count = (masked & 0x1FFC00) >> 5;
      // BP_LOADTLUT0 carries the source address in bits 0..20 only; bits 21..23 are
      // reserved and the GP ignores them. GXInitTlutObj writes just the 21-bit field
      // and the 8-bit register id, so whatever the caller's uninitialised GXTlutObj
      // held in between rides along (tobj.c and psdisp.c both use a stack local).
      // Mask to the real field or those stale bits become a wild address.
      uint32_t src = ((g_bp.reg[BP_LOADTLUT0] & 0x1FFFFFu) << 5) & 0x3FFFFFFFu;
      if (tmem_addr + count <= sizeof g_tmem) {
        std::memcpy(g_tmem + tmem_addr, host::ptr(0x80000000u | src, count), count);
        ++g_tmem_generation;
      }
      break;
    }
    case BP_TRIGGER_EFB_COPY: {
      EfbCopy c{};
      c.dest_addr = g_bp.reg[BP_EFB_ADDR] << 5;
      c.dest_stride = g_bp.reg[BP_MIPMAP_STRIDE] << 5;
      uint32_t tl = g_bp.reg[BP_EFB_TL], br = g_bp.reg[BP_EFB_BR];
      c.src_x = tl & 0x3FF; c.src_y = (tl >> 10) & 0x3FF;
      c.src_w = (br & 0x3FF) + 1; c.src_h = ((br >> 10) & 0x3FF) + 1;
      uint32_t tpf = bits(masked, 3, 4);
      c.format = tpf / 2 + (tpf & 1) * 8;
      c.to_xfb = bits(masked, 14, 1);
      c.clear = bits(masked, 11, 1);
      c.intensity = bits(masked, 15, 1);
      c.half_scale = bits(masked, 9, 1);
      c.is_depth = (g_bp.zcontrol() & 7) == 3;
      c.efb_alpha = (g_bp.zcontrol() & 7) == 1;   // RGBA6_Z24
      c.clear_color = ((g_bp.reg[BP_CLEAR_AR] & 0xFF) << 24) | ((g_bp.reg[BP_CLEAR_AR] & 0xFF00) << 8) |
                      ((g_bp.reg[BP_CLEAR_GB] & 0xFF00) >> 8 << 8) | (g_bp.reg[BP_CLEAR_GB] & 0xFF);
      // clear_color layout: A(31..24) R(23..16) G(15..8) B(7..0)
      c.clear_color = ((g_bp.reg[BP_CLEAR_AR] >> 8) & 0xFF) << 24 | (g_bp.reg[BP_CLEAR_AR] & 0xFF) << 16 |
                      ((g_bp.reg[BP_CLEAR_GB] >> 8) & 0xFF) << 8 | (g_bp.reg[BP_CLEAR_GB] & 0xFF);
      c.clear_z = g_bp.reg[BP_CLEAR_Z] & 0xFFFFFF;
      uint32_t yscale = g_bp.reg[BP_COPYYSCALE];
      c.y_scale = bits(masked, 10, 1) ? 256.0f / (float)yscale : (float)yscale / 256.0f;
      // The launcher over the running game: the game's picture becomes a texture and the frame goes
      // on to the launcher's own display copy.
      if (c.to_xfb) {
        const uint32_t picture = g_capture_picture.load(std::memory_order_relaxed);
        if (picture && c.dest_addr != g_capture_own.load(std::memory_order_relaxed)) {
          c.to_xfb = false;
          c.dest_addr = picture;
          c.dest_stride = 640 * 4;
          c.format = 6;   // RGBA8
          c.half_scale = c.intensity = c.is_depth = false;
          c.efb_alpha = false;   // opaque
          c.y_scale = 1.0f;
        }
      }
      // The game's own display copy (not the launcher's, not the game's picture taken under the launcher): the
      // ping display goes in first, or beside it when the window is presented.
      if (c.to_xfb && c.dest_addr != g_capture_own.load(std::memory_order_relaxed)) {
        c.ping_bar = osd::in_bar();
        draw_osd(!c.ping_bar);
      }
      if (!c.to_xfb) {
        if (const uint8_t* at = host::try_ptr(0x80000000u | (c.dest_addr & 0x3FFFFFFFu), sizeof c.guard)) {
          std::memcpy(c.guard, at, sizeof c.guard);
          c.guard_len = sizeof c.guard;
        }
      }
      g_frame.copies.push_back(c);
      g_frame.commands.push_back({FrameCommand::Copy, (uint32_t)g_frame.copies.size() - 1});
      ++g_efb_copies;
      if (c.to_xfb) {
        g_frame.sequence = ++g_frame_sequence;
        // Through the host, not guest memory: the native game keeps its scene in its own image, so
        // a read at the console address made every native match look like a menu to the renderer.
        { uint32_t major = 0, minor = 0, match_frame = 0;
          host::current_scene(&major, &minor, &match_frame);
          g_frame.scene_major = (uint8_t)major; g_frame.scene_minor = (uint8_t)minor;
          g_frame.source_retrace = host::retrace_count();
          g_frame.source_match_frame = match_frame; }
        {
          static uint16_t last_scene = 0xFFFF;
          const uint16_t scene = (uint16_t)(g_frame.scene_major << 8 | g_frame.scene_minor);
          if (scene != last_scene) { host::log("scene: major %02X minor %02X (frame %llu)", g_frame.scene_major, g_frame.scene_minor, (unsigned long long)g_frame.sequence); last_scene = scene; }
        }
        g_frame.time = host::now_seconds(); // completed snapshot availability anchors presentation
        g_frame.tick = host::tick_timing();
        g_frame.discontinuous = g_discontinuity;
        g_frame.hard_cut = g_hard_cut;
        g_discontinuity = false;
        g_hard_cut = false;
        g_frame.test_fill = latency_test_fill();
        if (g_backend && picture_held(g_frame.scene_major, g_frame.scene_minor)) {
          g_frame.clear();   // the picture is held: this frame is not shown
        } else if (g_backend) {
          host::perf::Scope submit_cost(host::perf::Stage::Submit);
          apply_pending_resize();
          // The log's controller-read-to-present line (input_timing.h): the backends mark this picture's present.
          if (const std::string line = host::input_timing::frame(g_frame.tick, (uint32_t)g_frame.scene_major << 8 | g_frame.scene_minor,
                                                                 g_frame.source_match_frame); !line.empty())
            host::log("%s", line.c_str());
          g_backend->submit_and_recycle(g_frame);
        }   // hands over the buffers, returns recycled ones
        else g_frame.clear();
        g_partial_mark = 0;
        g_texture_snapshots.end_frame();
        g_dl_calls.clear(); g_immediate_draws.clear();
        host::note_frame_submitted();   // the game now only waits for the retrace (audio pacing, host.cpp)
      }
      break;
    }
    default:
      break;
  }
}

// ---------------- XF ----------------
void xf_load(uint32_t address, uint32_t count, const uint8_t* data) {
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t a = address + i;
    if (a < 0x1058) g_xf.raw[a] = be32(data + i * 4);
  }
  if (address < 0x1000) g_xf_dirty = true;   // matrices or lights (DrawCall::xfm)
}

void xf_indexed_load(uint32_t op, uint32_t value) {
  uint32_t index = value >> 16, address = value & 0xFFF, size = ((value >> 12) & 0xF) + 1;
  uint32_t array = 12 + (op - 0x20) / 8;
  const uint8_t* src = array_ptr(array, index);
  xf_load(address, size, src);
}

// ---------------- command parsing ----------------
size_t parse_command(const uint8_t* d, size_t len);

void run_display_list(uint32_t addr, uint32_t size) {
  const uint8_t* p = host::try_ptr(addr, size);
  if (!p) { host::log("gx: display list outside RAM %08X+%X (parent %08X, vcd %08X/%08X)", addr, size, g_dl_addr, g_cp.reg[0x50], g_cp.reg[0x60]); return; }
  uint32_t saved_addr = g_dl_addr, saved_draw = g_dl_draw_ordinal, saved_call = g_dl_call_ordinal;
  g_dl_addr = addr; g_dl_draw_ordinal = 0; g_dl_call_ordinal = g_dl_calls[addr]++;
  size_t used = 0;
  bool previous_primitive = false;
  const bool saved_merge = g_merge_next_primitive;
  while (used < size) {
    const uint8_t op = p[used];
    const bool primitive = op >= 0x80 && op < 0xC0 && used + 3 <= size && be16(p + used + 1) != 0;
    g_merge_next_primitive = previous_primitive && primitive;
    size_t n = parse_command(p + used, size - used);
    if (!n) break;
    used += n;
    previous_primitive = primitive;
  }
  g_merge_next_primitive = saved_merge;
  g_dl_addr = saved_addr; g_dl_draw_ordinal = saved_draw; g_dl_call_ordinal = saved_call;
}

// The ping display and the clip notice (gx_osd.h): their squares drawn into the game's frame just before the game's display copy, as a
// display list runs, and the game's registers put back after (it sets no TEV colour or texture memory, and leaves
// the EFB's format alone; its textures come from gx_osd by address, see g_drawing_osd). Nothing when there are no
// lines.
static void draw_osd(bool lines) {
  static thread_local std::vector<uint8_t> commands;
  if (!osd::take_commands(commands, lines)) return;
  struct Saved { BPMemory bp; CPMemory cp; XFMemory xf; uint32_t bp_mask; };
  static thread_local Saved saved;
  saved.bp = g_bp; saved.cp = g_cp; saved.xf = g_xf; saved.bp_mask = g_bp_mask;
  const bool saved_merge = g_merge_next_primitive;
  g_merge_next_primitive = false;
  size_t used = 0;
  g_drawing_osd = true;
  while (used < commands.size()) {
    const size_t n = parse_command(commands.data() + used, commands.size() - used);
    if (!n) break;
    used += n;
  }
  g_drawing_osd = false;
  g_merge_next_primitive = saved_merge;
  g_bp = saved.bp; g_cp = saved.cp; g_xf = saved.xf; g_bp_mask = saved.bp_mask;
  ++g_cp_generation;
  g_xf_dirty = true; g_xf_block = nullptr;
}


static size_t parse_command_inner(const uint8_t* d, size_t len);
// Tests (MELEE_TEST_GX_OPSTATS=1): time and count per opcode, logged every 600 frames' worth of commands.
size_t parse_command(const uint8_t* d, size_t len) {
  static const bool stats = [] { const char* v = host::test_env::getenv("MELEE_TEST_GX_OPSTATS"); return v && *v == '1'; }();
  if (!stats) return parse_command_inner(d, len);
  static double ns[256] = {};
  static uint64_t n[256] = {}, total = 0;
  static int depth = 0;
  const uint8_t op = d[0] >= 0x80 && d[0] < 0xC0 ? 0x80 : d[0];
  const auto t0 = std::chrono::steady_clock::now();
  ++depth;
  const size_t r = parse_command_inner(d, len);
  --depth;
  const double dt = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
  ns[op] += op == 0x40 ? 0.0 : dt;   // display lists: their commands are counted themselves
  ++n[op];
  static double bp_ns[256] = {};
  static uint64_t bp_n[256] = {};
  if (op == 0x61 && len >= 2) { bp_ns[d[1]] += dt; ++bp_n[d[1]]; }
  static uint64_t next_log = 2000000;
  ++total;
  if (depth == 0 && total >= next_log) {
    next_log = total + 2000000;
    std::string line;
    char buf[64];
    for (int i = 0; i < 256; ++i)
      if (n[i]) { std::snprintf(buf, sizeof buf, " %02X:%llu/%.0fms", i, (unsigned long long)n[i], ns[i] / 1e6); line += buf; }
    host::log("gx opstats:%s", line.c_str());
    line.clear();
    for (int i = 0; i < 256; ++i)
      if (bp_ns[i] > 50e6) { std::snprintf(buf, sizeof buf, " %02X:%llu/%.0fms", i, (unsigned long long)bp_n[i], bp_ns[i] / 1e6); line += buf; }
    host::log("gx opstats bp:%s", line.c_str());
  }
  return r;
}

static size_t parse_command_inner(const uint8_t* d, size_t len) {
  uint8_t op = d[0];
  if (op == 0x00) return 1;
  if (op == 0x08) {
    if (len < 6) return incomplete(6);
    const uint32_t value = be32(d + 2);
    if (g_cp.reg[d[1]] != value) { g_cp.reg[d[1]] = value; ++g_cp_generation; }
    return 6;
  }
  if (op == 0x10) {
    if (len < 5) return incomplete(5);
    uint32_t count = (be16(d + 1) & 0xF) + 1, address = be16(d + 3);
    size_t need = 5 + count * 4;
    if (len < need) return incomplete(need);
    xf_load(address, count, d + 5);
    return need;
  }
  if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) {
    if (len < 5) return incomplete(5);
    xf_indexed_load(op, be32(d + 1));
    return 5;
  }
  if (op == 0x40) {
    if (len < 9) return incomplete(9);
    run_display_list(be32(d + 1), be32(d + 5));
    return 9;
  }
  if (op == 0x48) return 1;
  if (op == 0x61) { if (len < 5) return incomplete(5); bp_write(be32(d + 1)); return 5; }
  if (op >= 0x80 && op < 0xC0) {
    if (len < 3) return incomplete(3);
    uint32_t fmt = op & 7, count = be16(d + 1);
    const FormatCache& format = format_for(fmt);
    const VertexDesc& desc = format.desc;
    size_t need = 3 + (size_t)count * desc.size;
    if (len < need) return incomplete(need);
    // Nothing will draw this frame (--headless): its vertices are not decoded and no draw is
    // recorded; register loads, display lists and the frame end still run. Nothing here reaches
    // the simulation.
    if (count && !g_backend) return need;
    if (count) {
      uint32_t first = (uint32_t)g_frame.vertices.size();
      // With Windows out of commit (5.7 GB PCs, 0.1 GB left) growing the frame's vectors threw
      // bad_alloc on the simulation thread and ended the game ("internal error: bad allocation").
      // The draw is left out of this frame instead: what was recorded so far is put back (shrinking
      // never allocates) and the game goes on; the next frame tries again.
      const size_t draws = g_frame.draws.size(), segments = g_frame.segments.size(), commands = g_frame.commands.size();
      try {
        uint32_t components = decode_vertices(format, d + 3, count);
        uint32_t drawn = count;
        if ((op & 0xF8) == 0xB8) {
          // Points: each becomes the four corners of a square (Vertex::pad[0] 1..4), which the
          // vertex shader moves out by the point size (BP 0x22) in screen space, as Dolphin does.
          g_frame.vertices.resize((size_t)first + (size_t)count * 4);
          Vertex* v = g_frame.vertices.data() + first;
          for (uint32_t i = count; i-- > 0;)
            for (uint32_t k = 4; k-- > 0;) { v[i * 4 + k] = v[i]; v[i * 4 + k].pad[0] = (uint8_t)(k + 1); }
          drawn = count * 4;
        }
        record_draw(op & 0xF8, first, drawn, components);
      } catch (const std::bad_alloc&) {
        auto cut = [](auto& v, size_t n) { if (v.size() > n) v.erase(v.begin() + (ptrdiff_t)n, v.end()); };
        cut(g_frame.vertices, first);
        cut(g_frame.draws, draws);
        cut(g_frame.segments, segments);
        cut(g_frame.commands, commands);
        static uint64_t skipped = 0;
        const uint64_t n = ++skipped;
        if ((n & (n - 1)) == 0) {   // the 1st, 2nd, 4th, 8th...: a log line allocates too
          try { host::log("gx: not enough memory for a draw (%u vertices); %llu left out so far", count, (unsigned long long)n); }
          catch (...) {}
        }
      }
    }
    return need;
  }
  static int reported = 0;
  if (reported++ < 10) host::log("gx: unknown opcode %02X (list %08X, data %p, vcd %08X/%08X)", op, g_dl_addr, d, g_cp.reg[0x50], g_cp.reg[0x60]);
  return 1;
}

}  // namespace

static PresentPacer* g_present_pacer = nullptr;
void set_present_pacer(PresentPacer* pacer) { g_present_pacer = pacer; }

namespace {
std::atomic<int> g_hold_left{0};          // frames the picture is still held for (0: not held)
std::atomic<bool> g_hold_scene{false};    // ends at another scene than the first held frame's
int g_hold_major = -1, g_hold_minor = -1;  // that scene (-1: not seen yet); only the submitting thread
bool g_hold_reset = false;
std::atomic<bool> g_hold_new{false};
}
void hold_picture(int max_frames, bool until_scene_change) {
  g_hold_scene.store(until_scene_change, std::memory_order_relaxed);
  g_hold_new.store(true, std::memory_order_relaxed);
  g_hold_left.store(max_frames > 0 ? max_frames : 0, std::memory_order_release);
  host::log("gx: picture held (%d frames at most%s)", max_frames, until_scene_change ? ", until the scene changes" : "");
}
void release_picture() {
  if (g_hold_left.exchange(0, std::memory_order_acq_rel) > 0) host::log("gx: picture released");
}
// The frame being finished is not to be shown (the picture is held).
static bool picture_held(uint8_t major, uint8_t minor) {
  if (g_hold_left.load(std::memory_order_acquire) <= 0) return false;
  if (g_hold_new.exchange(false, std::memory_order_relaxed)) g_hold_reset = true;
  if (g_hold_reset) { g_hold_major = major; g_hold_minor = minor; g_hold_reset = false; }
  if (g_hold_scene.load(std::memory_order_relaxed) && (major != g_hold_major || minor != g_hold_minor)) {
    g_hold_left.store(0, std::memory_order_release);
    host::log("gx: picture released (scene %02X %02X)", major, minor);
    return false;
  }
  if (g_hold_left.fetch_sub(1, std::memory_order_acq_rel) == 1) host::log("gx: picture released (time)");
  return true;
}
PresentPacer* present_pacer() { return g_present_pacer; }

// ---------------- the GX thread ----------------
static void drain_fifo();
namespace {
// What the game's thread hands over: FIFO bytes, or a mark that belongs between two of them.
enum : uint8_t { kPieceBytes, kPieceBatch, kPieceDiscontinuity, kPieceHardCut, kPieceOverlayBegin, kPieceOverlayEnd };
struct Piece { std::vector<uint8_t> bytes; uint8_t kind = kPieceBytes; };
std::atomic<bool> g_threaded{false};
std::thread g_gx_thread;
std::mutex g_queue_mutex;
std::condition_variable g_queue_cv;
std::deque<Piece> g_queue;
std::vector<std::vector<uint8_t>> g_spare_bytes;   // handed-back buffers, kept for reuse
bool g_queue_stop = false;
std::atomic<uint64_t> g_published{0}, g_consumed{0};
std::vector<uint8_t> g_stage;                       // game's thread: bytes not yet handed over
void overlay_save();
void overlay_restore();
void (*g_wait_hook)() = nullptr;
constexpr size_t kPieceBytesMax = 8192;             // the GX thread starts on a piece this size

void push_piece(Piece&& p) {
  {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    g_queue.push_back(std::move(p));
    g_published.fetch_add(1, std::memory_order_relaxed);
  }
  g_queue_cv.notify_one();
}
std::vector<uint8_t> spare_bytes() {
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (g_spare_bytes.empty()) { std::vector<uint8_t> v; v.reserve(kPieceBytesMax + 64); return v; }
  std::vector<uint8_t> v = std::move(g_spare_bytes.back());
  g_spare_bytes.pop_back();
  return v;
}
void publish_stage() {
  if (g_stage.empty()) return;
  Piece p; p.bytes = std::move(g_stage); p.kind = kPieceBytes;
  g_stage = spare_bytes();
  push_piece(std::move(p));
}
void gx_thread_main() {
  // Above normal, as Melee Unlocked's render thread: the frame's last piece (its display copy, which
  // presents) is taken the moment it comes, not after other programs' threads.
#ifdef _WIN32
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
  for (;;) {
    Piece p;
    // A frame's pieces come close together: look for the next one for up to 1 ms before sleeping on
    // the condition variable, whose wake-up took 0.2-1 ms (Melee Unlocked's measurement). Between
    // frames the game waits for its tick and the thread goes to sleep as before.
    {
      const auto spin_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
      for (uint32_t i = 0; g_published.load(std::memory_order_acquire) <= g_consumed.load(std::memory_order_relaxed); ++i) {
        if ((i & 63) == 63 && std::chrono::steady_clock::now() >= spin_until) break;
        _mm_pause();
      }
    }
    {
      std::unique_lock<std::mutex> lock(g_queue_mutex);
      g_queue_cv.wait(lock, [] { return g_queue_stop || !g_queue.empty(); });
      if (g_queue.empty()) return;   // stopped, and nothing left
      p = std::move(g_queue.front());
      g_queue.pop_front();
    }
    switch (p.kind) {
      case kPieceDiscontinuity: g_discontinuity = true; break;
      case kPieceHardCut: g_discontinuity = true; g_hard_cut = true; break;
      case kPieceOverlayBegin: overlay_save(); break;
      case kPieceOverlayEnd: overlay_restore(); break;
      default:
        if (p.kind == kPieceBatch) ++g_fifo_batch;
        g_buf.insert(g_buf.end(), p.bytes.begin(), p.bytes.end());
        drain_fifo();
        break;
    }
    p.bytes.clear();
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      if (p.bytes.capacity() && g_spare_bytes.size() < 64) g_spare_bytes.push_back(std::move(p.bytes));
    }
    g_consumed.fetch_add(1, std::memory_order_release);   // after the piece's effects (PE flags, frames)
  }
}
}  // namespace

bool threaded() { return g_threaded.load(std::memory_order_relaxed); }

namespace {
std::atomic<uint64_t> g_pending_resize{0};   // 1 << 63 | w << 32 | h, or 0
void apply_pending_resize() {
  const uint64_t r = g_pending_resize.exchange(0, std::memory_order_acq_rel);
  if (r && g_backend) g_backend->resize((int)((r >> 32) & 0x7FFFFFFF), (int)(r & 0xFFFFFFFF));
}
}  // namespace
void resize_backend(Backend* backend, int w, int h) {
  if (!backend) return;
  if (!g_threaded.load(std::memory_order_relaxed) || backend != g_backend) { backend->resize(w, h); return; }
  g_pending_resize.store(1ull << 63 | (uint64_t)(uint32_t)w << 32 | (uint32_t)h, std::memory_order_release);
}
void set_wait_hook(void (*hook)()) { g_wait_hook = hook; }

void sync() {
  if (!g_threaded.load(std::memory_order_relaxed)) return;
  publish_stage();
  const uint64_t target = g_published.load(std::memory_order_relaxed);
  if (g_consumed.load(std::memory_order_acquire) >= target) return;
  host::perf::Scope wait_cost(host::perf::Stage::Wait);
  for (uint32_t spins = 0; g_consumed.load(std::memory_order_acquire) < target; ++spins) {
    if ((spins & 1023) == 1023 && g_wait_hook) g_wait_hook();
    if (spins < 20000) _mm_pause(); else std::this_thread::yield();
  }
}

bool busy() { return threaded() && g_consumed.load(std::memory_order_acquire) < g_published.load(std::memory_order_relaxed); }

struct SavedState {
  BPMemory bp;
  CPMemory cp;
  XFMemory xf;
  std::vector<uint8_t> tmem;
  int32_t tev_colors[4][4], tev_kcolors[4][4];
  uint32_t bp_mask;
};

namespace {
void capture_state(SavedState& s) {
  s.bp = g_bp; s.cp = g_cp; s.xf = g_xf;
  s.tmem.assign(g_tmem, g_tmem + sizeof g_tmem);
  std::memcpy(s.tev_colors, g_tev_colors, sizeof g_tev_colors);
  std::memcpy(s.tev_kcolors, g_tev_kcolors, sizeof g_tev_kcolors);
  s.bp_mask = g_bp_mask;
}
void apply_state(const SavedState& s) {
  g_bp = s.bp; g_cp = s.cp; g_xf = s.xf;
  ++g_cp_generation;
  g_xf_dirty = true; g_xf_block = nullptr;
  std::memcpy(g_tmem, s.tmem.data(), sizeof g_tmem);
  ++g_tmem_generation;
  std::memcpy(g_tev_colors, s.tev_colors, sizeof g_tev_colors);
  std::memcpy(g_tev_kcolors, s.tev_kcolors, sizeof g_tev_kcolors);
  g_bp_mask = s.bp_mask;
}
SavedState g_overlay_state;   // overlay_begin's (the GX thread's, or the game's thread unthreaded)
bool g_overlay_saved = false;
void overlay_save() { capture_state(g_overlay_state); g_overlay_saved = true; }
void overlay_restore() { if (g_overlay_saved) apply_state(g_overlay_state); g_overlay_saved = false; }
}  // namespace

std::shared_ptr<SavedState> save_state() {
  sync();   // the GX thread, if any, is idle with everything parsed: its state can be read here
  if (g_buf_pos != g_buf.size()) return nullptr;
  auto s = std::make_shared<SavedState>();
  capture_state(*s);
  return s;
}

void restore_state(const SavedState& s) {
  sync();
  apply_state(s);
}

void overlay_begin() {
  if (g_threaded.load(std::memory_order_relaxed)) {
    publish_stage();
    Piece p; p.kind = kPieceOverlayBegin;
    push_piece(std::move(p));
    return;
  }
  overlay_save();
}
void overlay_end() {
  if (g_threaded.load(std::memory_order_relaxed)) {
    publish_stage();
    Piece p; p.kind = kPieceOverlayEnd;
    push_piece(std::move(p));
    return;
  }
  overlay_restore();
}

void set_threaded(bool on) {
  if (on == g_threaded.load()) return;
  if (on) {
    g_stage.reserve(kPieceBytesMax + 64);
    { std::lock_guard<std::mutex> lock(g_queue_mutex); g_queue_stop = false; }
    g_gx_thread = std::thread(gx_thread_main);
    g_threaded.store(true);
    host::log("gx: decoding and drawing on a thread of their own");
  } else {
    sync();
    { std::lock_guard<std::mutex> lock(g_queue_mutex); g_queue_stop = true; }
    g_queue_cv.notify_all();
    if (g_gx_thread.joinable()) g_gx_thread.join();
    g_threaded.store(false);
  }
}

void mark_discontinuity(bool rollback) {
  if (g_threaded.load(std::memory_order_relaxed)) {   // between the bytes before and after it
    publish_stage();
    Piece p; p.kind = rollback ? kPieceDiscontinuity : kPieceHardCut;
    push_piece(std::move(p));
    return;
  }
  g_discontinuity = true; if (!rollback) g_hard_cut = true;
}

void set_latency_test(bool on) { g_latency_test.store(on, std::memory_order_relaxed); }
void set_presented_test_fill(int fill) { g_presented_fill.store(fill, std::memory_order_relaxed); }
int presented_test_fill() { return g_presented_fill.load(std::memory_order_relaxed); }

// ---- NVIDIA Reflex (gx_core.h) ----
static std::atomic<int> g_reflex_mode{0};
static std::atomic<Backend*> g_reflex_backend{nullptr};
static std::atomic<uint64_t> g_reflex_frame{0};
void reflex_set_mode(int mode) { g_reflex_mode.store(std::clamp(mode, 0, 2), std::memory_order_relaxed); }
int reflex_mode() { return g_reflex_mode.load(std::memory_order_relaxed); }
void reflex_allow(Backend* backend) { g_reflex_backend.store(backend); }
void reflex_frame_start() {
  Backend* backend = g_reflex_backend.load();
  if (!backend) return;
  const uint64_t frame = g_reflex_frame.fetch_add(1) + 1;
  backend->reflex_frame_start(g_reflex_mode.load(std::memory_order_relaxed), frame);
}
uint64_t reflex_frame() { return g_reflex_frame.load(); }
bool reflex_sleep_wanted() {
  static const bool wanted = [] { const char* v = std::getenv("MELEE_REFLEX_SLEEP"); return v && *v == '1'; }();
  return wanted;
}
Backend::~Backend() {
  Backend* self = this;
  g_reflex_backend.compare_exchange_strong(self, nullptr);
}

void init(Backend* backend) {
  g_backend = backend;
  std::memset(&g_bp, 0, sizeof g_bp);
  std::memset(&g_cp, 0, sizeof g_cp);
  ++g_cp_generation;
  std::memset(&g_xf, 0, sizeof g_xf);
  g_xf_dirty = true; g_xf_block = nullptr;
  std::memset(g_tmem, 0, sizeof g_tmem);
  ++g_tmem_generation;
  // Called again when the launcher hands the window to the game: nothing it drew may be taken for
  // the game's own memory, which boot allocates anew.
  g_texture_snapshots.clear();
  g_frame.clear();
  g_partial_mark = 0;
  g_frame.reserve_gameplay_capacity();
}

// Parses whatever complete commands g_buf now holds.
static void drain_fifo();

void write_fifo(uint32_t value, int bytes) {
  if (g_threaded.load(std::memory_order_relaxed)) {
    for (int i = 0; i < bytes; ++i) g_stage.push_back((uint8_t)(value >> (8 * (bytes - 1 - i))));
    if (g_stage.size() >= kPieceBytesMax) publish_stage();
    return;
  }
  const size_t at = g_buf.size();
  g_buf.resize(at + (size_t)bytes);   // one size update per write instead of a push_back per byte
  for (int i = 0; i < bytes; ++i) g_buf[at + i] = (uint8_t)(value >> (8 * (bytes - 1 - i)));
  drain_fifo();
}

// The same stream handed over in bulk, already in the pipe's big-endian byte order.
void set_display_capture(uint32_t picture, uint32_t own_xfb) {
  g_capture_own.store(own_xfb & 0x3FFFFFFFu, std::memory_order_relaxed);
  g_capture_picture.store(picture & 0x3FFFFFFFu, std::memory_order_relaxed);
}

void write_fifo_bytes(const uint8_t* data, size_t bytes) {
  if (g_threaded.load(std::memory_order_relaxed)) {
    publish_stage();
    Piece p; p.bytes = spare_bytes(); p.bytes.assign(data, data + bytes); p.kind = kPieceBatch;
    push_piece(std::move(p));
    return;
  }
  ++g_fifo_batch;
  g_buf.insert(g_buf.end(), data, data + bytes);
  drain_fifo();
}

static void drain_fifo() {
  if (g_buf.size() - g_buf_pos < g_parse_need) return;   // the pending command is still incomplete
  g_parse_need = 0;
  host::perf::Scope work_cost(host::perf::Stage::Decode);
  host::SimCostScope cost(host::SIM_DECODE);   // everything the simulation thread spends turning FIFO bytes into draws
  while (g_buf_pos < g_buf.size()) {
    size_t n = parse_command(g_buf.data() + g_buf_pos, g_buf.size() - g_buf_pos);
    if (!n) break;               // parse_command recorded how many bytes it needs
    g_buf_pos += n;
    g_parse_need = 0;            // a display list inside the command may have left a stale need
    ++g_commands;
  }
  if (g_buf_pos == g_buf.size()) { g_buf.clear(); g_buf_pos = 0; }
  else if (g_buf_pos >= 1 << 16) { g_buf.erase(g_buf.begin(), g_buf.begin() + g_buf_pos); g_buf_pos = 0; }
}

void stats(uint64_t* commands, uint64_t* draws, uint64_t* vertices, uint32_t* efb_copies) {
  if (commands) *commands = g_commands;
  if (draws) *draws = g_draws;
  if (vertices) *vertices = g_vertices;
  if (efb_copies) *efb_copies = g_efb_copies;
}

void display_list_stats(uint64_t* draws, uint64_t* vertices) {
  if (draws) *draws = g_dl_draws;
  if (vertices) *vertices = g_dl_vertices;
}

const uint8_t* tmem() { return g_tmem; }

}  // namespace gx
