// GX command processor: decodes the FIFO stream into register state and captured frames.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <array>
#include <memory>
#include <string>
#include <new>
#include <vector>
#include "gx_regs.h"
#include "../host/tick_timing.h"
#include "texture_snapshot.h"

namespace gx {

constexpr int EFB_WIDTH = 640, EFB_HEIGHT = 528;

#pragma pack(push, 1)
struct Vertex {
  float pos[3];
  float nrm[3];
  uint8_t col0[4];
  uint8_t col1[4];
  float uv[8][2];
  uint8_t posmtx;
  uint8_t texmtx[8];
  uint8_t pad[3];
};
#pragma pack(pop)
static_assert(sizeof(Vertex) == 108, "vertex layout");

// Components present in the vertex stream (VB_HAS_* in Dolphin).
enum : uint32_t {
  VB_HAS_POSMTXIDX = 1u << 0,
  VB_HAS_TEXMTXIDX0 = 1u << 1,   // ..7 -> bits 1..8
  VB_HAS_NRM0 = 1u << 10, VB_HAS_NRM1 = 1u << 11, VB_HAS_NRM2 = 1u << 12,
  VB_HAS_COL0 = 1u << 13, VB_HAS_COL1 = 1u << 14,
  VB_HAS_UV0 = 1u << 15,         // ..7 -> bits 15..22
};

// Snapshot of everything a draw needs; the backend replays these.
struct TextureRef {
  uint32_t addr = 0, width = 0, height = 0, format = 0, tlut_addr = 0, tlut_format = 0;
  uint32_t mode0 = 0, mode1 = 0;   // wrap/filter/lod
  uint32_t mip_levels = 1;
  std::shared_ptr<const TextureSnapshot> data;
  bool used = false;
};

struct DrawSegment {
  uint32_t first_vertex, vertex_count;
  uint32_t primitive;
};

enum class DrawTopology { Unsupported, Triangles, Lines };

// Appends one GX primitive's indices while preserving the boundary between adjacent commands.
// In particular, two strips must never grow a triangle across their shared batch boundary.
inline DrawTopology append_segment_indices(std::vector<uint32_t>& out, uint32_t primitive,
                                           uint32_t count, uint32_t base) {
  switch (primitive) {
    case 0x80: case 0x88:
      for (uint32_t i = 0; i + 3 < count; i += 4)
        out.insert(out.end(), {base+i, base+i+1, base+i+2, base+i, base+i+2, base+i+3});
      return DrawTopology::Triangles;
    case 0x90:
      for (uint32_t i = 0; i + 2 < count; i += 3)
        out.insert(out.end(), {base+i, base+i+1, base+i+2});
      return DrawTopology::Triangles;
    case 0x98:
      for (uint32_t i = 2; i < count; ++i) {
        if (i & 1) out.insert(out.end(), {base+i-1, base+i-2, base+i});
        else out.insert(out.end(), {base+i-2, base+i-1, base+i});
      }
      return DrawTopology::Triangles;
    case 0xA0:
      for (uint32_t i = 2; i < count; ++i)
        out.insert(out.end(), {base, base+i-1, base+i});
      return DrawTopology::Triangles;
    case 0xA8:
      for (uint32_t i = 0; i + 1 < count; i += 2)
        out.insert(out.end(), {base+i, base+i+1});
      return DrawTopology::Lines;
    case 0xB0:
      for (uint32_t i = 1; i < count; ++i)
        out.insert(out.end(), {base+i-1, base+i});
      return DrawTopology::Lines;
    case 0xB8:   // points, each already four vertices (its corners, gx_core): two triangles
      for (uint32_t i = 0; i + 3 < count; i += 4)
        out.insert(out.end(), {base+i, base+i+1, base+i+2, base+i, base+i+2, base+i+3});
      return DrawTopology::Triangles;
    default:
      return DrawTopology::Unsupported;
  }
}
// The XF matrix and light memory a draw reads (2.9 KB). Each draw used to carry its own copy; now
// draws with no write to that memory between them share one block, kept by the frame. A results
// screen draws ~7000 things a frame (mostly letters under one matrix), and copying this block for
// each cost ~6 ms of the game thread there.
struct XfBlock {
  float posMatrices[256];
  float normalMatrices[96];
  float postMatrices[256];
  uint8_t lights[8][64];           // raw light blocks (Light struct is 64 bytes)
};
const XfBlock& zero_xf_block();   // what a DrawCall points at until it is given its own
// Blocks for one frame: handed out in order, given back all at once (clear), memory kept.
class XfBlockPool {
public:
  XfBlock* add() {
    if (used_ == chunks_.size() * kChunk) chunks_.push_back(std::make_unique<XfBlock[]>(kChunk));
    XfBlock* b = &chunks_[used_ / kChunk][used_ % kChunk];
    ++used_;
    return b;
  }
  void clear() { used_ = 0; }
  size_t size() const { return used_; }
private:
  static constexpr size_t kChunk = 256;
  std::vector<std::unique_ptr<XfBlock[]>> chunks_;
  size_t used_ = 0;
};

struct DrawCall {
  // ~5 KB of register and matrix snapshots, recorded ~1400 times per simulation frame. Zeroing all
  // of that costs real time on the simulation thread, so record_draw (which overwrites every one of
  // those arrays) opts out with the tag below. Every other caller gets the safe zeroed default.
  struct SkipInit {};
  DrawCall() = default;
  explicit DrawCall(SkipInit) {}
  uint32_t primitive;              // GX primitive opcode & 0xF8
  uint32_t first_vertex, vertex_count;
  // Consecutive primitive commands in one display list share all render state. They are retained as
  // separate index ranges inside one backend draw instead of duplicating a 5 KB DrawCall for each.
  uint32_t first_segment = 0, segment_count = 0;
  uint32_t components;
  // Register snapshots used by shader generation and pipeline state.
  BPMemory bp;
  // XF matrices and lights, in a block of the frame's (Frame::xf_blocks) shared with neighbouring
  // draws; valid while the frame is.
  const XfBlock* xfm = &zero_xf_block();
  uint32_t xf_regs[0x58];          // 0x1000..0x1057
  uint32_t matrix_index_a, matrix_index_b;
  int32_t tev_colors[4][4];   // RGBA, signed 11-bit (BP E0-E7 writes with type 0)
  int32_t tev_kcolors[4][4];  // RGBA (type 1 writes)
  TextureRef textures[8] = {};     // snapshot_textures relies on `used` starting false
  int viewport_x = 0, viewport_y = 0, viewport_w = 0, viewport_h = 0;  // unused placeholders (computed by backend)
  // Stable identity of this draw across frames (display-list address + call ordinal + draw ordinal,
  // or texture/size/ordinal for immediate-mode draws). Used to pair draws for sub-frame rendering.
  uint64_t identity = 0;
  // Render-thread cache: the pipeline resolved for this draw (valid for the backend that set it).
  // Sub-frames re-present the same draws, so the shader UIDs are hashed once per simulation frame.
  mutable void* cached_pipeline = nullptr;
  mutable uint64_t cached_pipeline_owner = 0;
};

struct EfbCopy {
  uint32_t dest_addr, dest_stride, src_x, src_y, src_w, src_h;
  uint32_t format;   // copy format (tp_realFormat)
  bool to_xfb, clear, intensity, half_scale, is_depth;
  bool efb_alpha;     // the EFB pixel format keeps alpha (RGBA6_Z24); otherwise copies read alpha as 1, as on hardware
  uint32_t clear_color, clear_z;  // ARGB, 24-bit z
  float y_scale;
  bool ping_bar;      // the game's own display copy, with the ping display in the black bar beside it (gx_osd.h)
  // The guest bytes at dest_addr when the copy was made. The renderer keeps the copy on the GPU and
  // writes nothing back to RAM, so these bytes stay as they were until something else is put there.
  // A texture later drawn from dest_addr whose bytes differ is new data at that address (a file loaded
  // over a freed render target), not the copy: see copy_still_valid.
  uint32_t guard_len = 0;
  uint8_t guard[256];
};

// Whether a texture at an EFB copy's address still means that copy: the texture's bytes (its snapshot)
// begin with the bytes that lay there when the copy was made. No guard: yes, as before.
inline bool copy_still_valid(const uint8_t* guard, uint32_t guard_len, const std::vector<uint8_t>* texels) {
  if (!guard_len || !texels) return true;
  const size_t n = std::min<size_t>(guard_len, texels->size());
  return n == 0 || std::memcmp(guard, texels->data(), n) == 0;
}

struct FrameCommand {
  enum Kind { Draw, Copy } kind;
  uint32_t index;   // into draws or copies
};

// The frame's vertex storage leaves new elements uninitialised on resize (Vertex is plain data):
// decode_run writes every byte of each vertex it decodes, on the decode worker, so the simulation
// thread no longer zeroes about 4 MB a frame with Animelee CE only for the worker to overwrite it.
// resize(n, Vertex{}) still zeroes where a caller wants that.
template <class T>
struct UninitAllocator : std::allocator<T> {
  template <class U> struct rebind { using other = UninitAllocator<U>; };
  UninitAllocator() noexcept = default;
  template <class U> UninitAllocator(const UninitAllocator<U>&) noexcept {}
  template <class U> void construct(U* p) noexcept { ::new ((void*)p) U; }
  template <class U, class... A> void construct(U* p, A&&... a) { ::new ((void*)p) U(std::forward<A>(a)...); }
};
using VertexVector = std::vector<Vertex, UninitAllocator<Vertex>>;

struct Frame {
  VertexVector vertices;
  std::vector<DrawSegment> segments;
  std::vector<DrawCall> draws;
  std::vector<EfbCopy> copies;
  std::vector<FrameCommand> commands;
  XfBlockPool xf_blocks;           // the draws' XF memory (DrawCall::xfm)
  uint64_t sequence = 0;
  uint32_t source_retrace = 0, source_match_frame = 0;
  // The game's scene controller when this frame was finished: major scene (2 VS, 0x1C training,
  // 1 the menus) and the minor scene within it (2 is in-game for the match modes; the character and
  // stage selects come before it). Read on the simulation thread; the presentation thread decides
  // from it whether there is a match on screen.
  uint8_t scene_major = 0, scene_minor = 0;
  double time = 0.0;   // host seconds of the retrace this frame belongs to (see host::frame_time)
  host::TickTiming tick;   // latency trace: the tick that produced this frame (host::tick_timing)
  // The game's timeline jumped between the previous frame and this one: an online rollback loaded
  // an older state and simulated forward again. The two frames are not neighbours in time, so
  // nothing may be blended between them (see mark_discontinuity).
  bool discontinuous = false;
  // The jump was not an online rollback (a Training Lab load, a replay seek, skipped frames): the
  // new state can be anywhere, so not even a fighter's pose may be carried across it.
  bool hard_cut = false;
  // Display latency test (set_latency_test): -1 the picture as drawn, 0 all black, 1 all white. Decided
  // from the pads the game read for this frame, so a photodiode times the same input-to-photon path.
  int8_t test_fill = -1;
  // Reserve enough storage for an ordinary match before the first large scene is decoded. DrawCall
  // is about 5 KB, so a vector growth during a Stadium transformation can otherwise copy several
  // megabytes on the simulation thread and miss a 16.7 ms frame. Recycled frames retain this memory.
  void reserve_gameplay_capacity(size_t vertex_count = 65536, size_t draw_count = 1024,
                                 size_t segment_count = 2048, size_t command_count = 2048,
                                 size_t copy_count = 16) noexcept {
    // Headroom is optional. Under Windows commit pressure, a speculative reserve must
    // not terminate a frame that was already submitted successfully. Vector reserve
    // preserves existing storage on failure; real geometry can still use that capacity.
    try {
      vertices.reserve(vertex_count);
      draws.reserve(draw_count);
      segments.reserve(segment_count);
      commands.reserve(command_count);
      copies.reserve(copy_count);
    } catch (const std::bad_alloc&) {
      // Ordinary vector growth remains checked by its caller if actual geometry needs
      // more memory. Skipping this optimization does not omit any draw or game state.
    }
  }
  // sequence and time are reset too: a recycled frame is handed back to the producer as "cleared",
  // and the renderer decides when to present by comparing sequences. Leaving a stale one on a
  // buffer that is about to be refilled is only harmless while every producer remembers to assign
  // one before pushing.
  void clear() { vertices.clear(); segments.clear(); draws.clear(); copies.clear(); commands.clear(); xf_blocks.clear(); sequence = 0; source_retrace = source_match_frame = 0; time = 0.0; tick = {}; discontinuous = false; hard_cut = false; test_fill = -1; }
};

// Display latency test for photodiode testers that press X + D-pad Down (LDAT, pico lag testers;
// the Lossless adapter's test is the separate lag test launch, shim/mu_lagtest.c): while on, X + D-pad Down on any controller turns the picture all black, then switches it
// between black and white with each press; X + D-pad Up gives the picture back. Visual only: the game
// never sees it, so it is the same online. presented_test_fill is the fill of the frame a backend is
// drawing now (set in submit_frame), read by the overlay that paints it.
void set_latency_test(bool on);
void set_presented_test_fill(int fill);
int presented_test_fill();

inline bool frame_in_match(const Frame& f) {
  const uint8_t major = f.scene_major, minor = f.scene_minor;
  // Slippi online play is major scene 08: its character select is minor 0, the match minor 2, and
  // the screens around them (splash, results) other minors. Missing from the list below, an online
  // match used to be treated as a menu: sub-frame animation ran in its menu mode for whole matches.
  if (major == 0x08) return minor == 2;
  // Debug VS hosts replay playback: minor 1 is play and minor 3 is results.
  if (major == 0x0E) return minor == 1;
  // Event Match (including TM-CE) uses minor 0 for CSS, 1 for play and 2 for SSS.
  if (major == 0x2B) return minor == 1;
  // The 1P modes number their scenes their own way (the game's scene tables, gm/gmclassic.c,
  // gmadventure.c, gmallstar.c, gmmultiman.c, gmhomerun.c). With the "minor 2 and up" rule below,
  // the first fight of Classic (minor 1), Adventure (minor 1) and All-Star (minors 0 and 1) and the
  // only fight of the Stadium modes (minor 1) counted as a menu, and pausing there lost sub-frame
  // smoothing for the whole pause zoom, while their splash screens and cutscenes counted as matches.
  // Classic: 8 * stage + 1 is a fight, 8 * stage its splash, 0x68 and up the endings and the CSS.
  if (major == 0x03) return minor < 0x68 && (minor & 7) == 1;
  // Adventure: the fights by scene id (the rest are splashes, cutscenes, endings and the CSS).
  if (major == 0x04) {
    static constexpr uint8_t kFights[] = {0x01, 0x03, 0x09, 0x0A, 0x11, 0x12, 0x19, 0x1B, 0x21, 0x23, 0x25,
                                          0x29, 0x2B, 0x31, 0x3A, 0x3B, 0x41, 0x49, 0x51, 0x53, 0x59, 0x5C};
    for (uint8_t id : kFights) if (minor == id) return true;
    return false;
  }
  // All-Star: every scene below the endings is a fight or the rest area, which is one too.
  if (major == 0x05) return minor < 0x68;
  // Target Test, Home-Run Contest and Multi-Man Melee: minor 0 is the CSS, minor 1 the stage.
  if (major == 0x0F || (major >= 0x20 && major <= 0x26)) return minor == 1;
  // VS and its variants (Special Melee included): CSS 0, SSS 1, the match and what follows from 2.
  const bool match_mode = major == 0x02 || (major >= 0x10 && major <= 0x13) || major == 0x1B || major == 0x1C ||
                          (major >= 0x1D && major <= 0x1F);
  return match_mode && minor >= 2;
}

// Whether a frame's scene is presented wide when a widescreen mode is on. Every screen in the game
// is drawn through perspective cameras, which both widescreen modes widen (the Slippi code in the
// game, True 16:9 in build_projection), so every scene is, except the opening movie: a video on
// the 2D layer, which nothing widens and which would only be stretched.
// This used to be a list of the modes that play a match. The main menu was left out because its
// camera was not being widened (see is_authored_fullscreen), and the list also missed Home-Run
// Contest, Multi-Man Melee and the Special Melee modes. Every scene left out was shown squeezed
// into a 73:60 box when the Slippi code was on, since the game had widened it all the same.
// Marks the next finished frame as discontinuous. Called on the simulation thread when the game's
// state is replaced wholesale (a rollback's savestate load), which only the host knows about.
// rollback: an online rollback, a few frames back on the same match, so fighters may still be
// smoothed through it. Anything else is a hard cut.
void mark_discontinuity(bool rollback = false);

// Renderer interface shared by D3D12, D3D11, and future backends. The host calls
// these on the renderer's owning thread. This is internal C++, not the game ABI.
struct RenderOptions;
struct Backend {
  virtual ~Backend();   // gx_core.cpp: stops NVIDIA Reflex reaching a renderer that is gone
  // NVIDIA Reflex (gx::reflex_frame_start): at the start of each game frame, on the game's thread and
  // before input is read, a renderer that runs it applies `mode` when it changed (0 off, 1 low latency,
  // 2 low latency + boost), sleeps as long as the driver asks, and marks the simulation's start for
  // `frame`. The renderer marks the rest of that frame (simulation end, render submit, present) itself.
  virtual void reflex_frame_start(int mode, uint64_t frame) { (void)mode; (void)frame; }
  virtual const RenderOptions* presentation_options() const { return nullptr; }
  virtual void resize(int, int) {}
  virtual void presentation_stats(uint32_t* frames, uint32_t* pipelines, uint32_t* textures) const {
    if (frames) *frames = 0;
    if (pipelines) *pipelines = 0;
    if (textures) *textures = 0;
  }
  virtual std::string profile_line() const { return {}; }
  virtual void submit_frame(const Frame& frame) = 0;   // called at XFB copy
  // The frame so far, while the game is still building it (every few hundred commands): a renderer
  // may record and start that much on the GPU, so the GPU works while the game runs instead of after
  // it. The last command may still grow (merged primitives) and must be left for later. The same
  // Frame object comes back in later calls and in submit_frame; it is never one with fewer commands
  // than the last call saw, except after gx::init (a new start).
  virtual void submit_partial(const Frame&) {}
  // Queueing backends take the frame's buffers and hand back recycled ones (no copy, no
  // per-frame reallocation on the simulation thread); `frame` comes back cleared either way.
  virtual void submit_and_recycle(Frame& frame) { submit_frame(frame); frame.clear(); }
};

void init(Backend* backend);

// NVIDIA Reflex low-latency mode (Settings > Video > NVIDIA Reflex). Each game frame starts with the
// driver's sleep: it holds the frame's start (and so the input read) until the frame can go through
// the GPU and out with nothing waiting in line, and Boost keeps the GPU's clocks up between frames.
// Vulkan: VK_NV_low_latency2. Direct3D 11: NVAPI. Only NVIDIA drivers offer either; elsewhere nothing.
void reflex_set_mode(int mode);       // 0 off, 1 on, 2 on + boost; any thread, applied at the next frame start
int reflex_mode();
// The renderer to run it on (main.cpp), or none: CRT mode, flat-panel frame delay and the beam
// simulator time each frame themselves.
void reflex_allow(Backend* backend);
void reflex_frame_start();            // host::retrace, after the frame's timed wait, before input
// Whether the renderers also call the driver's Reflex sleep at each frame's start. Off by default, as
// in Melee Unlocked at 60 fps: the host's own 60 Hz clock already starts each frame and nothing queues
// with an immediate present, so the sleep could only start the frame later. The mode and the markers
// stay. MELEE_REFLEX_SLEEP=1 brings the sleep back.
bool reflex_sleep_wanted();
uint64_t reflex_frame();              // the current game frame's Reflex id (1, 2, ...), 0 before the first

// CRT mode (frame delay): a renderer with a pacer set finishes each frame on the GPU, lets the pacer
// hold it until the beam is where a flip cannot be seen, and presents it at once (Immediate).
struct PresentPacer {
  virtual ~PresentPacer() = default;
  virtual void frame_submitted() = 0;   // the game handed over the frame: its simulation is done
  virtual void gpu_submitted() {}       // the frame's GPU work is all handed to the driver (CPU recording done)
  virtual void frame_ready() = 0;       // the frame is finished on the GPU: wait for the flip window
  virtual void presented() = 0;         // right after the present call
  // Groovy MiSTer output: the pacer takes the finished picture itself (it is streamed over the
  // network, not shown by this PC). A renderer copies the display copy's EFB rectangle, at the
  // internal resolution (1x for the MiSTer), to memory the CPU reads, and hands it over once the
  // frame is finished on the GPU, before frame_ready. This works with the window hidden or minimized.
  virtual bool wants_pixels() const { return false; }
  virtual void frame_pixels(const uint8_t* rgba, int width, int height, size_t pitch) { (void)rgba; (void)width; (void)height; (void)pitch; }
  // The CRT beam simulator on a flat panel under frame delay (Display pacing > Frame delay): each game
  // frame is N refreshes, each flipped at once (no V-Sync) in its own vertical blank, so nothing waits
  // in a queue. beam_refreshes(): N when this pacer times the beam's refreshes, 0 when it does not (the
  // renderer then presents them with V-Sync and its own BeamPacer). Refresh 0 is the frame's own flip
  // (frame_ready, the present, presented, as any frame); for each refresh k (0 too), once its picture
  // is finished on the GPU, beam_refresh_due says whether it may still be shown: false only when it is
  // past its blank and the player chose to skip late refreshes rather than tear (it is then not
  // presented, so the last refresh stays up one refresh more). cost_s: GPU work still to come before
  // the present (0 when already finished). Refreshes 1..N-1: beam_refresh_ready waits for the blank,
  // then the present, then beam_refresh_presented.
  virtual int beam_refreshes() const { return 0; }
  // The refreshes are presented with V-Sync (the display flips each at its blank) instead of at once; the
  // pacer hands them over one at a time, so nothing queues, and leaves out one that would be late.
  virtual bool beam_refreshes_latched() const { return false; }
  virtual bool beam_refresh_due(int k, double cost_s) { (void)k; (void)cost_s; return true; }
  virtual void beam_refresh_ready(int k) { (void)k; }
  virtual void beam_refresh_presented(int k) { (void)k; }
  // Refresh k (1..N-1) belongs to the next game frame already: end this frame's cycle here, before
  // drawing it. The game keeps its own clock, so a cycle is now and then a refresh short; when one is
  // a refresh long, the renderer presents nothing more and the display keeps the last refresh up.
  virtual bool beam_cycle_over(int k) { (void)k; return false; }
  // How many refreshes this frame's cycle gets (asked once, before refresh 0; n: the usual N). The
  // renderer stretches the scan over them (Motion clarity > Beam timing > Stretch), so a short or long
  // cycle still lights the whole picture once. swap: one more or one less, if it can be (LCD protection).
  virtual int beam_cycle_refreshes(int n, bool swap) { (void)swap; return n; }
  // The cycle is over: when the refresh after its last one must be handed over (seconds from now) and how far
  // apart refreshes are. If no new cycle has begun by then, beam_keeper.h shows the last picture evenly
  // lit for that refresh, and each after it, telling beam_held which (0 the first); the next cycle then starts after
  // it. False: not timed here, nothing is held.
  virtual bool beam_hold_from(double* in_s, double* period_s) { (void)in_s; (void)period_s; return false; }
  virtual void beam_held(int k) { (void)k; }
  // When flips reached the screen (dxgi_flip_stats.h, Direct3D only): asked for by VRR + frame delay, to
  // tell whether VRR is really on. present_to_scan_s: from the present call to the refresh it was shown at.
  virtual bool wants_flip_times() const { return false; }
  virtual void flip_landed(double present_to_scan_s) { (void)present_to_scan_s; }
};
void set_present_pacer(PresentPacer* pacer);
// Keeps the picture on screen as it is while the game changes screens underneath (the lobby: into a room's
// select and back to the lobby's screen, so the menus between them never show). The game's frames are dropped,
// not presented, for at most max_frames; with until_scene_change the first frame of another scene than the
// first held one ends it (and is shown). release_picture ends it at once.
void hold_picture(int max_frames, bool until_scene_change);
void release_picture();
PresentPacer* present_pacer();
void write_fifo(uint32_t value, int bytes);   // write-gather pipe byte stream
// The GX thread (always on for the game): the FIFO is decoded, recorded and drawn on a thread of its own while the
// game goes on, as a console's GPU reads the FIFO behind its CPU, instead of on the game's thread
// one step after the other. The game's thread hands the bytes over in pieces and waits for the GX
// thread to catch up wherever the game could see what the GPU did (sync): before it sleeps, which is
// where draw-done and token interrupts reach it, and at each retrace, so a frame is presented before
// the next one starts (frame delay plans one frame at a time). Off: everything on the game's thread.
// set_threaded(false) waits for the thread to finish and stops it.
void set_threaded(bool on);
bool threaded();
void sync();
// The GX thread still has something to draw (a frame handed over now would wait behind it).
bool busy();
// How wide the picture in the window is for its height, as last presented (the mouse's place on it: host::window_pointer).
inline std::atomic<float> g_picture_aspect{73.0f / 60.0f};
// What the renderer draws at now, in multiples of 640x480, and how long the graphics card takes a frame: the newest frames
// weigh most (ms; 0 not known). For Options > Video's readouts (runtime/hle/video_menu.cpp).
inline std::atomic<int> g_drawn_scale{1};
inline std::atomic<float> g_gpu_frame_ms{0.0f};
inline void gpu_frame_took(double ms) {   // from the renderer's one thread
  const float was = g_gpu_frame_ms.load(std::memory_order_relaxed);
  g_gpu_frame_ms.store(was > 0.0f ? was + ((float)ms - was) * 0.05f : (float)ms, std::memory_order_relaxed);
}
// Drawing something else between two game frames (the in-game menu): the command processor's
// registers, matrices and texture memory as the game left them, put back before the game draws again.
// Calls sync() itself. Null while a command is half parsed (try again at the next frame).
struct SavedState;
std::shared_ptr<SavedState> save_state();
void restore_state(const SavedState& state);
// Drawing into the game's own frame (the lobby's live view over Training, before the game's display copy): the
// state saved where the stream is now and put back after the overlay's commands, in the stream's order, so the
// game's thread never waits for the GX thread. Not nested.
void overlay_begin();
void overlay_end();
// Called while sync waits (on the game's thread): Windows messages sent to the game window from the
// GX thread (a renderer resizing or restyling the window) are answered, or both threads would wait.
void set_wait_hook(void (*hook)());
// A window resize for the renderer: applied at once, or with the GX thread on, by that thread before
// the next frame (the renderer is that thread's alone).
void resize_backend(Backend* backend, int w, int h);
// The launcher drawn over the running game: each of the game's display copies goes to a texture at
// `picture` (guest physical, sampled like any EFB copy there) instead of the screen, and the frame goes
// on until a display copy to `own_xfb` (the launcher's) presents everything at once. 0 turns it off.
// Applies to copies as the command processor reaches them (so in order with the FIFO when threaded).
void set_display_capture(uint32_t picture, uint32_t own_xfb);
void write_fifo_bytes(const uint8_t* data, size_t bytes);   // the same stream in bulk, big-endian as the pipe carries it
void stats(uint64_t* commands, uint64_t* draws, uint64_t* vertices, uint32_t* efb_copies);
// The share of stats()' draws and vertices recorded inside display lists (models, stages); the rest
// is immediate-mode geometry (effects, HUD, text). Cumulative, like stats().
void display_list_stats(uint64_t* draws, uint64_t* vertices);
const uint8_t* tmem();

}  // namespace gx
