// D3D12 backend: replays captured GX frames into an EFB render target and presents XFB copies.
// Ported from Melee Unlocked's gx_d3d12.cpp (1.0.95) and cut down to what gx_d3d11.cpp does, so the
// three renderers draw the same picture: the generated HLSL (FXC vs_5_0/ps_5_0, the same blobs and
// recipes.bin as Direct3D 11), the blit shader, the EFB copy rules, MSAA/SSAA, the aspect modes, the
// CRT pacing and the Groovy MiSTer readback. Left out from Melee Unlocked's: DLSS/XeSS/FSR and frame
// generation, ray tracing and Remix, HDR, user and CRT shaders, texture packs, the looks, overlays,
// live views, sub-frames, flicker scans, the pipeline library and the pacing diagnostics.
//
// The D3D12 machinery (Melee Unlocked's):
//   two frame slots, each with its command allocator, upload pages and a fence value
//   upload rings for vertices, indices, per-draw constants and texture uploads
//   one root signature: b0 VS constants, b1 PS constants, t0-7 and s0-7 as descriptor tables
//   shader-visible descriptor heaps; a full heap is replaced (the old one kept until its frame is done)
//   pipeline state objects, compiled and created on worker threads
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "gx_cache_prune.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include "fullscreen_state.h"
#include "gx_adapter.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "gx_d3d12.h"
#include "nvapi_reflex.h"
#include "gx_backend.h"
#include "exi_slippi.h"
#include "gx_shader.h"
#include "gx_uber_d3d.h"
#include "gx_texture.h"
#include "gx_osd.h"
#include "beam_pacer.h"
#include "beam_presenter.h"
#include "dxgi_flip_stats.h"
#include "host.h"
#include "input_timing.h"
#include "sim_work.h"
#include "window.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

using Microsoft::WRL::ComPtr;

namespace gx {
namespace {

// Topology codes of the shared recipes.bin: D3D12_PRIMITIVE_TOPOLOGY_TYPE's values.
enum : uint32_t { TOPO_LINE = 2, TOPO_TRIANGLE = 3 };

constexpr int FRAME_SLOTS = 2;            // frames recorded ahead of the GPU
constexpr UINT SRV_HEAP_SIZE = 65536;
constexpr UINT SAMPLER_HEAP_SIZE = 2048;
// RTV heap: 0-2 the back buffers, 3 the EFB, 4 an EFB copy being drawn, 5 the multisampled EFB.
constexpr UINT RTV_EFB = 3, RTV_COPY = 4, RTV_MSAA = 5, RTV_BEAM = 6, RTV_COUNT = RTV_BEAM + gx::kBeamPictures;   // RTV_BEAM on: the beam simulator's pictures
// DSV heap: 0 the EFB depth, 1 the multisampled depth.
constexpr UINT DSV_EFB = 0, DSV_MSAA = 1, DSV_COUNT = 2;
constexpr size_t VS_CONSTANT_BYTES = sizeof(VSConstants);
constexpr size_t VS_CONSTANT_STRIDE = (VS_CONSTANT_BYTES + 255) & ~size_t(255);
constexpr size_t PS_CONSTANT_STRIDE = (sizeof(PSConstants) + 255) & ~size_t(255);

double g_prof[8]; uint64_t g_prof_draws = 0, g_pipe_hits = 0, g_pipe_lookups = 0, g_pipe_creates = 0, g_pipe_skips = 0;
// Sampling an address the game has copied the EFB into: found in the copy registry, or not found
// and therefore decoded from guest RAM, which for a render target holds nothing the GPU wrote.
uint64_t g_efb_tex_hit = 0, g_efb_tex_miss = 0;
struct Stopwatch {
  static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
  double t = now(); double lap() { double n = now(), d = n - t; t = n; return d; }
};

void check(HRESULT hr, const char* what) { if (FAILED(hr)) host::die("D3D12: %s failed (%08X)", what, (unsigned)hr); }
// Startup steps that may legitimately fail on an old machine: the caller falls back to Direct3D 11.
void require(HRESULT hr, const char* what) {
  if (FAILED(hr)) { char buf[160]; snprintf(buf, sizeof buf, "%s failed (%08X)", what, (unsigned)hr); throw std::runtime_error(buf); }
}

struct PipeKey {
  uint64_t vs, ps;
  uint32_t blend, zmode, cull, topology, pixel_format, samples;
  bool operator==(const PipeKey& o) const {
    return vs == o.vs && ps == o.ps && blend == o.blend && zmode == o.zmode && cull == o.cull &&
        topology == o.topology && pixel_format == o.pixel_format && samples == o.samples;
  }
};
struct PipeKeyHash { size_t operator()(const PipeKey& k) const {
  const uint64_t fields[] = {k.vs, k.ps, k.blend, k.zmode, k.cull, k.topology, k.pixel_format, k.samples};
  return (size_t)hash_bytes(fields, sizeof fields);
} };

// What a draw binds. Held by pointer in DrawCall::cached_pipeline, so the map owns them through
// unique_ptr and never moves them.
struct Pipeline {
  ComPtr<ID3D12PipelineState> pso;
  D3D12_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
};

struct TextureEntry {
  ComPtr<ID3D12Resource> resource;
  uint32_t width = 0, height = 0, levels = 1;
  uint64_t last_used = 0;
};
// Video memory an RGBA8 texture takes, near enough for keeping the cache inside its budget.
uint64_t texture_bytes(uint32_t w, uint32_t h, uint32_t levels) {
  const uint64_t base = (uint64_t)w * h * 4;
  return levels > 1 ? base + base / 3 : base;
}

using TextureSetKey = std::array<ID3D12Resource*, 8>;
struct TextureSetHash {
  size_t operator()(const TextureSetKey& k) const { return (size_t)hash_bytes(k.data(), sizeof(ID3D12Resource*) * k.size()); }
};
struct SamplerSetKey {
  uint32_t mode0[8], mode1[8], anisotropy;
  bool operator==(const SamplerSetKey& o) const { return std::memcmp(this, &o, sizeof *this) == 0; }
};
struct SamplerSetHash { size_t operator()(const SamplerSetKey& k) const { return (size_t)hash_bytes(&k, sizeof k); } };

struct PipelineRecipe {   // binary-compatible with the other backends' recipes.bin
  uint32_t topology = 0, components = 0;
  BPMemory bp{};
  uint32_t xf[0x58]{};
};

// Upload pages, one set per frame slot, kept until that slot's fence has passed. A page that fills
// is followed by an overflow page instead of dropping draws; overflow pages go when the slot comes
// round again. (Melee Unlocked's Ring.)
class Ring {
  struct Page {
    ComPtr<ID3D12Resource> buffer;
    uint8_t* cpu = nullptr;
    size_t size = 0, offset = 0;
  };
  ID3D12Device* device_ = nullptr;
  size_t page_size_ = 0, current_ = 0, slot_ = 0;
  std::vector<Page> slots_[FRAME_SLOTS];
  std::vector<Page>& pages() { return slots_[slot_]; }
  HRESULT create_page(size_t size, Page* p) {
    *p = Page{}; p->size = size;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = size; rd.Height = 1;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    HRESULT hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&p->buffer));
    if (SUCCEEDED(hr)) hr = p->buffer->Map(0, nullptr, (void**)&p->cpu);
    if (FAILED(hr)) { p->buffer.Reset(); p->cpu = nullptr; }
    return hr;
  }
 public:
  void init(ID3D12Device* dev, size_t size) {
    device_ = dev; page_size_ = size;
    for (auto& set : slots_) {
      Page p;
      require(create_page(size, &p), "upload page");
      set.push_back(std::move(p));
    }
  }
  // Selects the page set of frame slot `slot`, whose previous GPU work has completed.
  void reset(size_t slot) {
    slot_ = slot; current_ = 0;
    for (auto& p : pages()) p.offset = 0;
    if (pages().size() > 1) pages().resize(1);
  }
  bool alloc(size_t bytes, size_t align, uint8_t** cpu, D3D12_GPU_VIRTUAL_ADDRESS* gpu) {
    size_t off = (pages()[current_].offset + align - 1) & ~(align - 1);
    if (off > pages()[current_].size || bytes > pages()[current_].size - off) {
      Page page;
      if (FAILED(create_page(std::max(page_size_, (bytes + align - 1) & ~(align - 1)), &page))) return false;
      ++current_;
      pages().push_back(std::move(page));
      off = 0;
    }
    auto& p = pages()[current_];
    *cpu = p.cpu + off; *gpu = p.buffer->GetGPUVirtualAddress() + off;
    p.offset = off + bytes;
    return true;
  }
  ID3D12Resource* resource() { return pages()[current_].buffer.Get(); }
};

// D3D12 backends never share DrawCall::cached_pipeline with a D3D11 one (whose ids start at 2^32).
static std::atomic<uint64_t> next_backend_id{0x200000000ull};

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
  D3D12_RESOURCE_BARRIER b{};
  b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  b.Transition.pResource = resource;
  b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = before;
  b.Transition.StateAfter = after;
  return b;
}

// The blit (EFB -> back buffer, and the half-scale and depth EFB copies): gx_d3d11.cpp's shader, its
// 16 constants given as root constants. POINT_SAMPLER picks the point static sampler (CRT mode).
// rect: xy scale and zw offset of the source uv; sharp.xy one source texel; box.xy the averaging
// box when the source is larger than the target; color.w < -1.5 a depth copy, < 0 an opaque copy.
const char* kBlitShader = R"(
Texture2D src : register(t0);
#ifdef POINT_SAMPLER
SamplerState samp : register(s1);
#else
SamplerState samp : register(s0);
#endif
cbuffer C : register(b0) { float4 rect; float4 sharp; float4 box; float4 color; };
struct O { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
O VS(uint id : SV_VertexID) { O o; float2 p = float2((id << 1) & 2, id & 2); o.pos = float4(p * float2(2,-2) + float2(-1,1), 0, 1); o.uv = p * rect.xy + rect.zw; return o; }
// Downsampling: average the whole footprint of one output pixel (a box of taps x taps bilinear
// samples) instead of one bilinear sample, which at 3x or more would skip most of the rendered pixels.
float4 downsample_at(float2 uv) {
  int nx = (int)box.x, ny = (int)box.y;
  if (nx <= 1 && ny <= 1) return src.Sample(samp, uv);
  float2 foot = sharp.xy * float2(nx, ny);   // footprint of one output pixel in uv
  float4 acc = 0;
  for (int y = 0; y < ny; ++y)
    for (int x = 0; x < nx; ++x)
      acc += src.Sample(samp, uv + (float2(x, y) + 0.5) / float2(nx, ny) * foot - 0.5 * foot);
  return acc / (nx * ny);
}
// box.z > 0: Deflicker (render_options.h): that far, one line of 480, to the lines above and below.
float4 downsample(float2 uv) {
  float4 c = downsample_at(uv);
  if (box.z <= 0.0) return c;
  return c * 0.5 + (downsample_at(uv - float2(0, box.z)) + downsample_at(uv + float2(0, box.z))) * 0.25;
}
float4 PS(O i) : SV_Target {
  if (color.w < -1.5) {
    uint z = min((uint)((1.0 - src.Sample(samp, i.uv).r) * 16777216.0), 0xFFFFFFu);
    return float4(float3((z >> 16) & 255u, (z >> 8) & 255u, z & 255u) / 255.0, 1.0);
  }
  float4 c = downsample(i.uv);
  // Copies from an EFB without alpha read as opaque on hardware.
  if (color.w < 0.0) return float4(c.rgb, 1.0);
  return c;
})";

class D3D12Backend : public Backend {
 public:
  D3D12Backend(HWND hwnd, int w, int h, const RenderOptions& o) : hwnd_(hwnd), opts_(o), client_w_(w), client_h_(h) {
    // The window as it is now, not the size asked for: main.cpp makes a borderless fullscreen window
    // before the renderer exists, so its resize to the monitor never reached us. The buffers were made
    // at the window size setting and stretched over the screen, which ignored the aspect setting.
    // (Vulkan asks its surface for the size, so it never had this.)
    { RECT client{}; if (GetClientRect(hwnd_, &client) && client.right > 0 && client.bottom > 0) { client_w_ = client.right; client_h_ = client.bottom; } }
    init();
    try {
      start_shader_workers();
      if (const char* off = std::getenv("MELEE_NO_UBERSHADERS"); !(off && *off == '1') && opts_.shader_mode != 0) uber_code_ = uber_bytecode(opts_.shader_cache);
      prewarm_pipelines();
    } catch (...) { stop_shader_workers(); throw; }   // the worker threads must not outlive a failed start
    starting_ = false;
  }
  ~D3D12Backend() override {
    beam_presenter_.stop();      // first: its thread draws and presents
    beam_release(beam_pacer_);   // before anything: the game must not wait on a gone display
    if (fence_ && queue_) wait_gpu();
    if (swapchain_) swapchain_->SetFullscreenState(FALSE, nullptr);
    stop_shader_workers();
    integrate_compiled_pipelines();
    save_pipeline_recipes();
    if (frame_latency_waitable_) CloseHandle(frame_latency_waitable_);
    if (fence_event_) CloseHandle(fence_event_);
  }
  const RenderOptions& options() const { return opts_; }
  const RenderOptions* presentation_options() const override { return &opts_; }
  void presentation_stats(uint32_t* frames, uint32_t* pipelines, uint32_t* textures) const override {
    if (frames) *frames = frames_presented();
    if (pipelines) *pipelines = pipeline_count();
    if (textures) *textures = texture_count();
  }
  std::string profile_line() const override { return d3d12_profile_line(); }
  void submit_frame(const Frame& frame) override;
  // NVIDIA Reflex (gx_core.h), on the game's thread: NvAPI_D3D_Sleep is meant to be called from the
  // thread that starts each frame, and the D3D12 device is free-threaded.
  void reflex_frame_start(int mode, uint64_t frame) override {
    if (!reflex_on_) return;
    const nvapi::Api& a = nvapi::api();
    if (mode != reflex_applied_.load()) {
      nvapi::SleepMode m = nvapi::sleep_mode(mode);
      const int status = a.set_sleep_mode(device_.Get(), &m);
      reflex_applied_.store(mode);
      host::log("d3d12: NVIDIA Reflex %s%s", mode == 0 ? "off" : mode == 2 ? "on + boost" : "on",
                status == 0 ? "" : " (the driver refused the sleep mode)");
    }
    if (mode == 0) return;
    if (reflex_sleep_wanted()) a.sleep(device_.Get());   // markers only by default (gx_core.h)
    reflex_marker(nvapi::SimulationStart, frame);
  }
  void resize(int w, int h) override {
    if (w == client_w_ && h == client_h_) return;
    client_w_ = w; client_h_ = h;
    create_swapchain_targets(true);
    if (opts_.efb_scale == 0 && pick_scale() != scale_) {
      host::log("d3d12: dropping %zu EFB copy textures, internal scale %d -> %d", efb_copies_.size(), scale_, pick_scale());
      drop_efb_copies(); create_efb();
    }
  }
  uint32_t frames_presented() const { return frames_presented_; }
  uint32_t pipeline_count() const { return (uint32_t)pipelines_.size(); }
  uint32_t texture_count() const { return (uint32_t)textures_.size(); }

 private:
  const uint64_t backend_id_ = next_backend_id.fetch_add(1);
  // During construction a failure means "this machine cannot run D3D12": throw so the caller can
  // fall back to Direct3D 11. Afterwards (a resolution change mid-session) it is a fatal error.
  bool starting_ = true;
  void fail(HRESULT hr, const char* what) const { if (SUCCEEDED(hr)) return; if (starting_) require(hr, what); check(hr, what); }
  void init();
  void create_swapchain(bool waitable);
  void create_swapchain_targets(bool resize);
  void wait_frame_latency();
  void apply_fullscreen_mode();
  void create_efb();
  void drop_efb_copies();
  int pick_scale() const;
  float output_aspect() const;
  void output_size(int* vw, int* vh) const;
  void bind_efb_targets();
  void resolve_efb();
  void wait_gpu();
  void wait_fence(uint64_t value);
  D3D12_CPU_DESCRIPTOR_HANDLE rtv(UINT index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_heap_->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)index * rtv_size_; return h;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE dsv(UINT index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE h = dsv_heap_->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)index * dsv_size_; return h;
  }
  bool msaa_on() const { return msaa_samples_ > 1 && msaa_color_; }

  // ---- pipelines ----
  struct ShaderJob { PipeKey key; VSUid vsu; PSUid psu; PipelineRecipe recipe; bool uber = false; };   // uber: an ubershader PSO
  struct ShaderResult { PipeKey key; ComPtr<ID3D12PipelineState> pso; PipelineRecipe recipe; bool uber = false; };
  Pipeline* uber_pipeline(const PipeKey& key, const VSUid& vsu, const PSUid& psu, bool now = false);
  bool uber_ready() const { return uber_code_ && uber_code_->state.load(std::memory_order_acquire) == 1; }
  bool uber_only() const { return opts_.shader_mode == 1 && uber_ready(); }
  // Ubershaders mode: the renderer waits for them before the first frame (about 9 s the first time a
  // build runs, with the progress panel; milliseconds once cached). If they fail, the other modes' way.
  void wait_for_ubershaders() {
    if (opts_.shader_mode != 1 || !uber_code_) return;
    const double panel_after = host::now_seconds() + 0.4;
    bool panel = false;
    while (uber_code_->state.load(std::memory_order_acquire) == 0) {
      if (host::now_seconds() >= panel_after) { host::loading_show(L"Compiling the ubershaders (first launch of this version)", 0, 1); panel = true; }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (panel) host::loading_close();
  }
  Pipeline* get_pipeline(const DrawCall& dc, uint32_t topo_type, D3D12_PRIMITIVE_TOPOLOGY topology);
  Pipeline* fallback_pipeline(const PipeKey& key, const DrawCall& dc, D3D12_PRIMITIVE_TOPOLOGY topology);
  ComPtr<ID3D12PipelineState> create_pso(const PipeKey& key, ID3DBlob* vs, ID3DBlob* ps);
  Pipeline* add_pipeline(const PipeKey& key, ComPtr<ID3D12PipelineState> pso);
  void shader_worker();
  void integrate_compiled_pipelines();
  void start_shader_workers();
  void stop_shader_workers();
  void prewarm_pipelines();
  void save_pipeline_recipes();
  bool compile_shaders(const PipeKey& key, const VSUid& vsu, const PSUid& psu, ComPtr<ID3DBlob>& vs, ComPtr<ID3DBlob>& ps);
  bool load_shader_blob(const std::string& path, ComPtr<ID3DBlob>& blob);
  void save_shader_blob(const std::string& path, ID3DBlob* blob);

  // ---- resources ----
  TextureEntry* get_texture(const TextureRef& t);
  void rotate_heap(D3D12_DESCRIPTOR_HEAP_TYPE type);
  uint32_t reserve_srvs(uint32_t count);
  D3D12_GPU_DESCRIPTOR_HANDLE srv_for(ID3D12Resource* resource, bool depth);
  D3D12_GPU_DESCRIPTOR_HANDLE bind_textures(const DrawCall& dc);
  D3D12_GPU_DESCRIPTOR_HANDLE bind_samplers(const DrawCall& dc);
  void execute_copy(const EfbCopy& copy);
  void present_efb(const EfbCopy& copy);
  void clear_efb(const EfbCopy& copy);
  void blit(D3D12_GPU_DESCRIPTOR_HANDLE src, const float rect[16]);

  // ---- The CRT beam simulator (beam_shader.h, beam_sim.h, beam_pacer.h), as Vulkan's: present_efb draws
  // the picture into one of its pictures at the window's size, and beam_presenter_'s thread scans it over N
  // refreshes, each its own small command list and Present(1, 0). The game does not wait for them.
  static constexpr int kBeamSlots = 4;    // command allocators in turn: one comes round again 4 refreshes later
  bool beam_on_ = false;                  // asked for and possible here; beam_n_ says whether it runs
  int beam_n_ = 0;                        // refreshes per game frame on this display; 0: off (normal presents)
  bool beam_logged_ = false;
  ComPtr<ID3D12Resource> beam_img_[kBeamPictures];    // PIXEL_SHADER_RESOURCE between uses
  uint64_t beam_ready_[kBeamPictures] = {};   // fence_ value that finishes each picture
  int beam_into_ = -1;                        // composed this frame, to publish once submitted
  float pic_rect_[4] = {0, 0, 1, 1};      // the picture's rectangle in the window (present_efb's viewport)
  ComPtr<ID3D12RootSignature> beam_root_;
  ComPtr<ID3D12PipelineState> beam_pso_;
  ComPtr<ID3D12DescriptorHeap> beam_heap_;   // its own (srv_heap_ is replaced when full): views [cur, prev] at (cur * kBeamPictures + prev) * 2
  ComPtr<ID3D12CommandAllocator> beam_alloc_[kBeamSlots];
  ComPtr<ID3D12GraphicsCommandList> beam_list_;
  uint64_t beam_fence_[kBeamSlots] = {};
  ComPtr<ID3D12Fence> beam_done_;            // the beam's own: beam_presenter_'s thread submits
  uint64_t beam_done_value_ = 0;
  int beam_slot_ = 0;
  BeamPacer beam_pacer_;
  void init_beam();
  void beam_resize();
  bool beam_show(const BeamPresenter::Pick& pick);        // one refresh, on beam_presenter_'s thread
  int beam_pass(int cur, int prev, const BeamConstants& k);   // draws one refresh into the back buffer; its slot
  BeamPresenter beam_presenter_{beam_pacer_};   // whoever touches the beam or the swap chain takes it first

  HWND hwnd_;
  RenderOptions opts_;
  int client_w_, client_h_;
  int scale_ = 1;
  int efb_w_ = EFB_WIDTH, efb_h_ = EFB_HEIGHT;
  bool toggle_exclusive_ = false;   // Alt+Enter left exclusive fullscreen: the next one goes back to it
  bool exclusive_entered_ = false;   // since the window was last windowed; Windows may have ended it (Alt+Tab, a display gone)
  int windowed_w_ = 0, windowed_h_ = 0;   // the window's client size before exclusive fullscreen resized it
  bool occluded_ = false;   // Present said DXGI_STATUS_OCCLUDED: minimized or alt-tabbed out of fullscreen
  bool widescreen_sent_ = false;
  int anisotropy_applied_ = 0, ssaa_applied_ = 0;
  bool allow_tearing_ = false;
  FlipStats flip_stats_;   // when flips reached the screen, for VRR + frame delay's check
  // The frame latency waitable object (at most one frame in line for the display, as Direct3D 11's
  // SetMaximumFrameLatency(1)). Exclusive fullscreen refuses it, so a session that starts exclusive
  // has none, and one that starts without exclusive shows borderless until the next launch.
  bool swapchain_waitable_ = false, exclusive_deferred_ = false;
  HANDLE frame_latency_waitable_ = nullptr;
  int waitable_timeouts_ = 0;
  UINT swapchain_flags() const {
    return (allow_tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | (swapchain_waitable_ ? DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0);
  }
  // NVIDIA Reflex (NVAPI): reflex_on_ when the driver took a sleep mode for this device.
  bool reflex_on_ = false;
  std::atomic<int> reflex_applied_{-1};
  uint64_t reflex_frame_id_ = 0;   // the game frame the picture in progress ends (GX thread)
  void reflex_marker(int32_t marker, uint64_t frame) {
    if (!reflex_on_ || frame == 0 || reflex_applied_.load() <= 0) return;
    nvapi::LatencyMarker m{};
    m.version = (uint32_t)sizeof(m) | (1u << 16); m.frame_id = frame; m.marker = marker;
    nvapi::api().set_latency_marker(device_.Get(), &m);
  }

  ComPtr<IDXGIFactory4> factory_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandQueue> present_queue_;   // the swap chain's: queue_, or the beam's own
  UINT buffers_ = 3;                           // the swap chain's
  ComPtr<IDXGISwapChain3> swapchain_;
  FullscreenState fullscreen_state_;
  ComPtr<ID3D12Resource> backbuffers_[3];
  ComPtr<ID3D12DescriptorHeap> rtv_heap_, dsv_heap_, srv_heap_, sampler_heap_;
  UINT rtv_size_ = 0, dsv_size_ = 0, srv_size_ = 0, sampler_size_ = 0;
  ComPtr<ID3D12CommandAllocator> allocators_[FRAME_SLOTS];
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  HANDLE fence_event_ = nullptr;
  uint64_t fence_value_ = 0;
  uint64_t slot_fence_[FRAME_SLOTS] = {};
  int slot_ = 0;
  // Released resources and replaced descriptor heaps a frame in flight may still use: kept until
  // that frame's slot comes round again (after its fence).
  std::vector<ComPtr<ID3D12Resource>> frame_garbage_[FRAME_SLOTS];
  std::vector<ComPtr<ID3D12DescriptorHeap>> descriptor_garbage_[FRAME_SLOTS];

  ComPtr<ID3D12Resource> efb_color_, efb_depth_;
  // MSAA: the EFB is drawn into these; efb_color_/efb_depth_ hold the resolve (colour averaged, depth
  // from sample 0) that every reader samples. 1 = off.
  ComPtr<ID3D12Resource> msaa_color_, msaa_depth_;
  UINT msaa_samples_ = 1;
  int msaa_applied_ = 1;
  bool efb_needs_clear_ = false;   // made anew: cleared at the start of the next recorded frame
  ComPtr<ID3D12RootSignature> root_, blit_root_;
  ComPtr<ID3D12PipelineState> blit_pso_, blit_point_pso_, depth_resolve_pso_;
  ComPtr<ID3D12Resource> tap_readback_;   // Groovy MiSTer output: the picture for the CPU (present_efb)
  UINT tap_w_ = 0, tap_h_ = 0, tap_pitch_ = 0;
  bool tapped_ = false;

  Ring vertex_ring_, index_ring_, constant_ring_, upload_ring_;

  std::string shader_cache_root_;
  std::vector<PipelineRecipe> pipeline_recipes_;
  bool prewarming_ = false;
  std::unordered_map<PipeKey, std::unique_ptr<Pipeline>, PipeKeyHash> pipelines_;
  std::unordered_set<PipeKey, PipeKeyHash> pipelines_pending_;
  struct FallbackKey { uint32_t blend, zmode, cull, topology, pixel_format, samples, variant;
    bool operator==(const FallbackKey& o) const { return std::memcmp(this, &o, sizeof *this) == 0; } };
  struct FallbackKeyHash { size_t operator()(const FallbackKey& k) const { return (size_t)hash_bytes(&k, sizeof k); } };
  std::unordered_map<FallbackKey, std::unique_ptr<Pipeline>, FallbackKeyHash> fallback_pipelines_;
  std::unordered_map<uint64_t, ComPtr<ID3DBlob>> vs_blobs_, ps_blobs_;
  std::unordered_map<uint64_t, TextureEntry> textures_;
  std::unordered_map<uint32_t, TextureEntry> efb_copies_;
  std::unordered_map<uint32_t, std::vector<uint8_t>> copy_guards_;   // EfbCopy::guard of each copy
  // Diagnostic for the Fountain of Dreams reflection, which exists only as an EFB copy: every
  // address ever used as a copy destination (see gx_d3d11.cpp).
  std::unordered_set<uint32_t> copy_dests_;
  // Descriptor tables already written, by the resources (or sampler modes) they hold. Textures are
  // keyed by pointer, so the sets are forgotten whenever a texture is released.
  std::unordered_map<TextureSetKey, uint32_t, TextureSetHash> texture_sets_;
  std::unordered_map<SamplerSetKey, uint32_t, SamplerSetHash> sampler_sets_;
  uint32_t srv_cursor_ = 0, sampler_cursor_ = 0;

  std::mutex shader_mutex_;
  std::condition_variable shader_cv_, shader_done_cv_;
  std::deque<ShaderJob> shader_jobs_;
  std::vector<ShaderResult> shader_done_;
  std::vector<std::thread> shader_threads_;
  bool shader_quit_ = false;
  // Ubershaders (gx_ubershader.h, gx_uber_d3d.h): a draw whose shaders are still compiling is drawn
  // with them (the same pixels) instead of the generic stand-in. Their PSOs, one per fixed-function
  // state, are made on the shader workers behind every pipeline a draw waits for; a state whose PSO
  // is not there yet still gets the stand-in.
  static constexpr uint64_t kUberVS = 0x5542455244334453ull, kUberPS = 0x5542455244335053ull;   // "UBERD3DS", "UBERD3PS"
  std::shared_ptr<UberBytecode> uber_code_;
  bool uber_queued_known_ = false;
  std::unordered_set<PipeKey, PipeKeyHash> uber_states_;   // Ubershaders mode's prewarm
  UberConstants uber_constants_{};
  bool uber_draw_ = false;
  uint64_t uber_draws_ = 0, uber_logged_ = 0;
  int shader_wait_budget_us_ = 0;
  bool capturing_efb_ = false;

  // ---- per-frame plan (built before any GPU work, see submit_frame) ----
  struct DrawPlan {
    uint32_t first_index = 0, index_count = 0, base_vertex = 0;
    D3D12_GPU_VIRTUAL_ADDRESS vs_constants = 0, ps_constants = 0;
    uint32_t topo_type = TOPO_TRIANGLE;
    D3D12_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    bool valid = false;
  };
  std::vector<DrawPlan> plans_;
  std::vector<uint32_t> index_scratch_;
  std::vector<uint8_t> decode_scratch_;
  D3D12_VERTEX_BUFFER_VIEW frame_vbv_{};
  D3D12_INDEX_BUFFER_VIEW frame_ibv_{};
  void execute_draw(const DrawCall& dc, const DrawPlan& plan);

  uint64_t frame_counter_ = 0;
  // The game texture cache's budget: a quarter of the adapter's dedicated memory, floor 256 MB,
  // ceiling 2 GB (as Direct3D 11). trim_textures evicts the least recently drawn above it.
  uint64_t texture_budget_bytes_ = 512ull * 1024 * 1024;
  double texture_trim_time_ = 0;
  void trim_textures();
  // GPU time per frame for the "gpu:" line: two timestamps per frame slot, read back when the slot
  // comes round again (after its fence: never a stall).
  ComPtr<ID3D12QueryHeap> timer_heap_;
  ComPtr<ID3D12Resource> timer_rb_[FRAME_SLOTS];
  uint64_t timer_freq_ = 0;
  bool timer_pending_[FRAME_SLOTS] = {};
  double gpu_frame_ms_sum_ = 0; uint32_t gpu_frame_ms_samples_ = 0;   // since the last "gpu:" line
  void read_gpu_timer();
  uint32_t frames_presented_ = 0;
};

// ---------------------------------------------------------------- setup
void D3D12Backend::init() {
  require(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)), "dxgi factory");
  ComPtr<IDXGIAdapter1> adapter, chosen;
  if (opts_.adapter_luid_set) {
    // CRT mode: the GPU that drives the CRT, whatever is faster. Rendering anywhere else would add a
    // copy between GPUs to every frame.
    for (UINT i = 0; factory_->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i) {
      DXGI_ADAPTER_DESC1 desc; adapter->GetDesc1(&desc);
      if (desc.AdapterLuid.LowPart == opts_.adapter_luid_low && desc.AdapterLuid.HighPart == opts_.adapter_luid_high) { chosen = adapter; break; }
    }
    if (!chosen) host::log("d3d12: the CRT's GPU was not found among the adapters; using the fastest");
  }
  for (UINT i = 0; !chosen && enum_adapter_fastest_first(factory_.Get(), i, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i) {
    DXGI_ADAPTER_DESC1 desc; adapter->GetDesc1(&desc);
    if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr))) continue;
    chosen = adapter;
  }
  if (!chosen) throw std::runtime_error("no adapter makes a Direct3D 12 device");
  require(D3D12CreateDevice(chosen.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)), "device creation");
  {
    DXGI_ADAPTER_DESC1 desc; chosen->GetDesc1(&desc);
    char name[128]; WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof name, nullptr, nullptr);
    const D3D_FEATURE_LEVEL asked[] = {D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D12_FEATURE_DATA_FEATURE_LEVELS levels{_countof(asked), asked, D3D_FEATURE_LEVEL_11_0};
    device_->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &levels, sizeof levels);
    host::log("d3d12: using %s (feature level %d.%d)", name, (levels.MaxSupportedFeatureLevel >> 12) & 0xF, (levels.MaxSupportedFeatureLevel >> 8) & 0xF);
    texture_budget_bytes_ = std::clamp<uint64_t>((uint64_t)desc.DedicatedVideoMemory / 4,
                                                 256ull * 1024 * 1024, 2048ull * 1024 * 1024);
  }
  D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  require(device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_)), "queue");
  {
    ComPtr<IDXGIFactory5> factory5;
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory_.As(&factory5)) && SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof tearing)))
      allow_tearing_ = tearing != FALSE;
    // CRT mode flips the moment frame delay says. Borderless does that only with tearing presents
    // (otherwise the desktop composes it a refresh later); without them, exclusive fullscreen, which
    // keeps the desktop's mode: the one Switchres set.
    if (opts_.crt) {
      host::log("d3d12: CRT mode, %s", allow_tearing_ ? "borderless with immediate (tearing) presents" : "no tearing presents here: exclusive fullscreen");
      if (!allow_tearing_) opts_.exclusive_fullscreen = true;
    }
  }
  // The CRT beam simulator: for flat panels (never in CRT mode, where the tube scans by itself). Decided
  // before the swap chain, which its thread presents on a queue of its own, ahead of the game's work: a game frame
  // that keeps the GPU busy for longer than a refresh would hold refreshes up otherwise.
  beam_on_ = opts_.beam_sim && !opts_.crt;
  present_queue_ = queue_;
  if (beam_on_) {
    qd.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
    if (FAILED(device_->CreateCommandQueue(&qd, IID_PPV_ARGS(present_queue_.ReleaseAndGetAddressOf())))) {
      present_queue_ = queue_;
      host::log("d3d12: CRT beam simulator: no second queue; its refreshes wait for the game's GPU work");
    }
  }
  if (opts_.exclusive_fullscreen)
    host::log("d3d12: exclusive fullscreen: the frame latency waitable object is not allowed there; the frame slots hold the queue instead");
  create_swapchain(!opts_.exclusive_fullscreen);
  // NVIDIA Reflex: NVAPI loads only with NVIDIA's driver, and the driver takes a sleep mode only for
  // its own GPU's device.
  if (nvapi::api().ok) {
    nvapi::SleepMode off = nvapi::sleep_mode(0);
    reflex_on_ = nvapi::api().set_sleep_mode(device_.Get(), &off) == 0;
  }
  host::log("d3d12: NVIDIA Reflex %s", reflex_on_ ? "available (NVAPI)" : "not offered (needs an NVIDIA GPU and driver)");

  D3D12_DESCRIPTOR_HEAP_DESC hd{};
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = RTV_COUNT;
  require(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv_heap_)), "rtv heap");
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV; hd.NumDescriptors = DSV_COUNT;
  require(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dsv_heap_)), "dsv heap");
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = SRV_HEAP_SIZE; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  require(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&srv_heap_)), "srv heap");
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER; hd.NumDescriptors = SAMPLER_HEAP_SIZE;
  require(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&sampler_heap_)), "sampler heap");
  rtv_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  dsv_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
  srv_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  sampler_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);

  for (auto& a : allocators_) require(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)), "allocator");
  require(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators_[0].Get(), nullptr, IID_PPV_ARGS(&list_)), "list");
  list_->Close();
  require(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "fence");
  fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!fence_event_) throw std::runtime_error("fence event");
  {
    // Frame timing (see read_gpu_timer). A queue without timestamps reports 0 ms in the gpu: line.
    D3D12_QUERY_HEAP_DESC qhd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, FRAME_SLOTS * 2, 0};
    bool ok = SUCCEEDED(device_->CreateQueryHeap(&qhd, IID_PPV_ARGS(&timer_heap_))) && SUCCEEDED(queue_->GetTimestampFrequency(&timer_freq_)) && timer_freq_;
    for (int i = 0; ok && i < FRAME_SLOTS; ++i) {
      D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
      D3D12_RESOURCE_DESC rd{};
      rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = 2 * sizeof(uint64_t); rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
      rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      ok = SUCCEEDED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&timer_rb_[i])));
    }
    if (!ok) {
      timer_heap_.Reset(); timer_freq_ = 0;
      for (auto& r : timer_rb_) r.Reset();
      host::log("d3d12: GPU timestamp queries unavailable; the gpu: line reports 0 ms");
    }
  }

  create_swapchain_targets(false);
  create_efb();
  if (opts_.exclusive_fullscreen) apply_fullscreen_mode();

  // The shader cache directory is shared with the Direct3D 11 backend: vs_5_0/ps_5_0 bytecode is identical.
  CreateDirectoryA(opts_.shader_cache.c_str(), nullptr);
  shader_cache_root_ = opts_.shader_cache;
  opts_.shader_cache += "/" GX_SHADER_CACHE_VERSION;
  CreateDirectoryA(opts_.shader_cache.c_str(), nullptr);
  if (const unsigned long long freed = gx::prune_old_shader_caches(shader_cache_root_, GX_SHADER_CACHE_VERSION))
    host::log("shaders: removed the shader caches of earlier builds (%.0f MB)", freed / 1048576.0);

  vertex_ring_.init(device_.Get(), 16 << 20);
  index_ring_.init(device_.Get(), 8 << 20);
  constant_ring_.init(device_.Get(), 32 << 20);
  upload_ring_.init(device_.Get(), 32 << 20);

  // Root signature: b0 (VS constants), b1 (PS constants), t0-7, s0-7.
  D3D12_DESCRIPTOR_RANGE srv_range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 0, 0, 0};
  D3D12_DESCRIPTOR_RANGE samp_range{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 8, 0, 0, 0};
  D3D12_ROOT_PARAMETER params[5]{};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; params[0].Descriptor.ShaderRegister = 0; params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
  params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; params[1].Descriptor.ShaderRegister = 1; params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; params[2].DescriptorTable.NumDescriptorRanges = 1;
  params[2].DescriptorTable.pDescriptorRanges = &srv_range; params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; params[3].DescriptorTable.NumDescriptorRanges = 1;
  params[3].DescriptorTable.pDescriptorRanges = &samp_range; params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  // b2: the ubershaders' block (gx_ubershader.h), read by both of their stages.
  params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; params[4].Descriptor.ShaderRegister = 2; params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_ROOT_SIGNATURE_DESC rsd{5, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
  ComPtr<ID3DBlob> sig, err;
  require(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err), "root signature");
  require(device_->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root_)), "root signature object");

  // Blit root signature: t0 as a table, the 16 blit constants as root constants (b0), a linear (s0)
  // and a point (s1) static sampler. The MSAA depth resolve uses it too.
  D3D12_STATIC_SAMPLER_DESC ss[2]{};
  for (int i = 0; i < 2; ++i) {
    ss[i].Filter = i ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    ss[i].AddressU = ss[i].AddressV = ss[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    ss[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER; ss[i].MaxLOD = D3D12_FLOAT32_MAX; ss[i].MaxAnisotropy = 1;
    ss[i].ShaderRegister = (UINT)i; ss[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  }
  D3D12_DESCRIPTOR_RANGE blit_range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
  D3D12_ROOT_PARAMETER bp[2]{};
  bp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; bp[0].DescriptorTable.NumDescriptorRanges = 1;
  bp[0].DescriptorTable.pDescriptorRanges = &blit_range; bp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  bp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; bp[1].Constants.ShaderRegister = 0;
  bp[1].Constants.Num32BitValues = 16; bp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_ROOT_SIGNATURE_DESC brsd{2, bp, 2, ss, D3D12_ROOT_SIGNATURE_FLAG_NONE};
  require(D3D12SerializeRootSignature(&brsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err), "blit root signature");
  require(device_->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&blit_root_)), "blit root signature object");
  {
    ComPtr<ID3DBlob> bvs, bps, pps;
    const D3D_SHADER_MACRO point[] = {{"POINT_SAMPLER", "1"}, {nullptr, nullptr}};
    const size_t n = strlen(kBlitShader);
    require(D3DCompile(kBlitShader, n, nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0, &bvs, &err), "blit vs");
    require(D3DCompile(kBlitShader, n, nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &bps, &err), "blit ps");
    require(D3DCompile(kBlitShader, n, nullptr, point, nullptr, "PS", "ps_5_0", 0, 0, &pps, &err), "blit point ps");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = blit_root_.Get();
    pd.VS = {bvs->GetBufferPointer(), bvs->GetBufferSize()}; pd.PS = {bps->GetBufferPointer(), bps->GetBufferSize()};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;
    require(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&blit_pso_)), "blit pipeline");
    pd.PS = {pps->GetBufferPointer(), pps->GetBufferSize()};
    require(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&blit_point_pso_)), "blit point pipeline");
  }
  {
    // MSAA depth resolve (resolve_efb): sample 0 of the multisampled depth into the EFB depth.
    const char* dr = "Texture2DMS<float> msdepth : register(t0);\n"
                     "float4 VS(uint id : SV_VertexID) : SV_Position { float2 p = float2((id << 1) & 2, id & 2); return float4(p * 2 - 1, 0, 1); }\n"
                     "float PS(float4 pos : SV_Position) : SV_Depth { return msdepth.Load(int2(pos.xy), 0); }\n";
    ComPtr<ID3DBlob> dvs, dps, derr;
    if (SUCCEEDED(D3DCompile(dr, strlen(dr), nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0, &dvs, &derr)) &&
        SUCCEEDED(D3DCompile(dr, strlen(dr), nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &dps, &derr))) {
      D3D12_GRAPHICS_PIPELINE_STATE_DESC dd{};
      dd.pRootSignature = blit_root_.Get();
      dd.VS = {dvs->GetBufferPointer(), dvs->GetBufferSize()}; dd.PS = {dps->GetBufferPointer(), dps->GetBufferSize()};
      dd.SampleMask = UINT_MAX;
      dd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; dd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; dd.RasterizerState.DepthClipEnable = FALSE;
      dd.DepthStencilState.DepthEnable = TRUE; dd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
      dd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
      dd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
      dd.NumRenderTargets = 0; dd.DSVFormat = DXGI_FORMAT_D32_FLOAT; dd.SampleDesc.Count = 1;
      if (FAILED(device_->CreateGraphicsPipelineState(&dd, IID_PPV_ARGS(&depth_resolve_pso_)))) host::log("d3d12: MSAA depth resolve pipeline failed");
    } else host::log("d3d12: MSAA depth resolve shader failed");
  }
  if (beam_on_) init_beam();
}

// The swap chain, with the frame latency waitable object when `waitable` is set and the driver
// allows it (Melee Unlocked's create_swapchain). Any earlier swap chain must be released first.
void D3D12Backend::create_swapchain(bool waitable) {
  if (frame_latency_waitable_) { CloseHandle(frame_latency_waitable_); frame_latency_waitable_ = nullptr; }
  waitable_timeouts_ = 0;
  DXGI_SWAP_CHAIN_DESC1 sd{};
  sd.Width = client_w_; sd.Height = client_h_; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = buffers_; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  // No DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH: with it, going exclusive changes the display mode
  // to match the window. Without it exclusive fullscreen keeps the desktop's own mode and refresh rate.
  swapchain_waitable_ = waitable;
  sd.Flags = swapchain_flags();
  ComPtr<IDXGISwapChain1> sc1;
  HRESULT hr = factory_->CreateSwapChainForHwnd(present_queue_.Get(), hwnd_, &sd, nullptr, nullptr, &sc1);
  if (FAILED(hr) && waitable) {
    host::log("d3d12: swap chain with the frame latency waitable object refused (0x%08X); presenting with the default queue", (unsigned)hr);
    swapchain_waitable_ = false;
    sd.Flags = swapchain_flags();
    hr = factory_->CreateSwapChainForHwnd(present_queue_.Get(), hwnd_, &sd, nullptr, nullptr, &sc1);
  }
  fail(hr, "swapchain");
  fail(sc1.As(&swapchain_), "swapchain3");
  factory_->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
  if (swapchain_waitable_) {
    ComPtr<IDXGISwapChain2> sc2;
    if (SUCCEEDED(swapchain_.As(&sc2))) {
      const HRESULT latency_hr = sc2->SetMaximumFrameLatency(1);
      if (FAILED(latency_hr)) host::log("d3d12: SetMaximumFrameLatency(1) failed (0x%08X)", (unsigned)latency_hr);
      frame_latency_waitable_ = sc2->GetFrameLatencyWaitableObject();
    }
    if (frame_latency_waitable_) host::log("d3d12: waitable swap chain, at most one frame in line for the display");
    else host::log("d3d12: frame latency waitable object unavailable on this swap chain; presenting with the default queue");
  }
}

// Blocks until DXGI has room for another presented frame (at most one in line). A wait that fails
// or keeps timing out gives up for the session rather than slowing the game to the timeout.
void D3D12Backend::wait_frame_latency() {
  if (!frame_latency_waitable_) return;
  const DWORD result = [&] { host::perf::Scope wait_cost(host::perf::Stage::Wait);
    return WaitForSingleObjectEx(frame_latency_waitable_, 100, FALSE); }();
  if (result == WAIT_OBJECT_0) { waitable_timeouts_ = 0; return; }
  if (result == WAIT_TIMEOUT) {
    if (++waitable_timeouts_ < 3) return;
    host::log("d3d12: frame latency wait timed out three frames in a row; presenting with the default queue from now on");
  } else {
    host::log("d3d12: frame latency wait failed (%lu); presenting with the default queue from now on", (unsigned long)result);
  }
  CloseHandle(frame_latency_waitable_);
  frame_latency_waitable_ = nullptr;
}

void D3D12Backend::create_swapchain_targets(bool resize) {
  const BeamPresenter::Hold keep(beam_presenter_);
  if (resize) wait_gpu();
  for (auto& b : backbuffers_) b.Reset();
  if (resize) {
    // As Direct3D 11: a resize that fails is tried again keeping the old size, and DXGI's refusal in
    // the middle of a fullscreen change (INVALID_CALL) keeps the old buffers until the next change.
    DXGI_SWAP_CHAIN_DESC1 sd{}; swapchain_->GetDesc1(&sd);
    HRESULT hr = swapchain_->ResizeBuffers(buffers_, client_w_, client_h_, DXGI_FORMAT_R8G8B8A8_UNORM, swapchain_flags());
    if (FAILED(hr)) {
      host::log("d3d12: resize to %ux%u failed (%08X); keeping %ux%u", client_w_, client_h_, (unsigned)hr, sd.Width, sd.Height);
      client_w_ = (int)sd.Width; client_h_ = (int)sd.Height;
      if (hr != DXGI_ERROR_INVALID_CALL) hr = swapchain_->ResizeBuffers(buffers_, sd.Width, sd.Height, DXGI_FORMAT_R8G8B8A8_UNORM, swapchain_flags());
      else hr = S_OK;
    }
    fail(hr, "resize");
  }
  for (UINT i = 0; i < buffers_; ++i) {
    fail(swapchain_->GetBuffer(i, IID_PPV_ARGS(&backbuffers_[i])), "backbuffer");
    device_->CreateRenderTargetView(backbuffers_[i].Get(), nullptr, rtv(i));
  }
  if (beam_pso_) beam_resize();   // the beam's pictures follow the window (the GPU is idle here); at start, init_beam
}

void D3D12Backend::apply_fullscreen_mode() {
  if (!swapchain_) return;
  const BeamPresenter::Hold keep(beam_presenter_);
  BOOL was_exclusive = FALSE;
  swapchain_->GetFullscreenState(&was_exclusive, nullptr);
  fullscreen_state_.exclusive_active = was_exclusive != FALSE;
  // Exclusive fullscreen refuses a swap chain made with the frame latency waitable object, and a
  // second swap chain for the window mid-session was refused on players' machines (Melee Unlocked):
  // a session that started windowed or borderless shows borderless fullscreen, and exclusive starts
  // with the next launch.
  if (opts_.exclusive_fullscreen && swapchain_waitable_ && !exclusive_deferred_) {
    exclusive_deferred_ = true;
    host::log("d3d12: exclusive fullscreen starts with the next launch; borderless fullscreen for the rest of this session");
  }
  if (!opts_.exclusive_fullscreen) exclusive_deferred_ = false;
  const bool want_exclusive = opts_.exclusive_fullscreen && !exclusive_deferred_;
  if ((was_exclusive != FALSE) == want_exclusive) {
    if (!want_exclusive) {
      host::window_set_fullscreen(fullscreen_state_.borderless(opts_, exclusive_deferred_));
      // Windows had already ended exclusive fullscreen: the window still gets its own size back.
      if (exclusive_entered_ && !host::window_is_fullscreen() && windowed_w_ > 0) host::window_set_client_size(windowed_w_, windowed_h_);
      exclusive_entered_ = false;
    }
    return;
  }
  wait_gpu();
  for (auto& b : backbuffers_) b.Reset();
  if (was_exclusive) {
    const HRESULT hr = swapchain_->SetFullscreenState(FALSE, nullptr);
    fullscreen_state_.exclusive_active = FAILED(hr);
    if (FAILED(hr)) host::log("d3d12: leaving exclusive fullscreen failed (0x%08X)", (unsigned)hr);
  }
  if (host::window_is_fullscreen()) host::window_set_fullscreen(false);
  if (want_exclusive) {
    // ResizeTarget below makes the window the monitor's size first, and leaving exclusive
    // fullscreen gives that size back: the size it had is kept and given back then.
    RECT before{};
    if (!exclusive_entered_ && GetClientRect(hwnd_, &before) && before.right >= 320 && before.bottom >= 240) { windowed_w_ = before.right; windowed_h_ = before.bottom; }
    ComPtr<IDXGIOutput> output;
    DXGI_OUTPUT_DESC desc{};
    if (SUCCEEDED(swapchain_->GetContainingOutput(&output)) && SUCCEEDED(output->GetDesc(&desc))) {
      DXGI_MODE_DESC mode{};
      mode.Width = (UINT)(desc.DesktopCoordinates.right - desc.DesktopCoordinates.left);
      mode.Height = (UINT)(desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top);
      mode.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      if (mode.Width >= 320 && mode.Height >= 240) swapchain_->ResizeTarget(&mode);
    }
    HRESULT hr = E_FAIL;
    fullscreen_state_.enter_exclusive([&] {
      hr = swapchain_->SetFullscreenState(TRUE, nullptr);
      return SUCCEEDED(hr);
    });
    exclusive_entered_ = SUCCEEDED(hr);
    if (FAILED(hr)) {
      host::log("d3d12: exclusive fullscreen unavailable (0x%08X); using borderless fullscreen", (unsigned)hr);
      host::window_set_fullscreen(fullscreen_state_.borderless(opts_));
      RECT client{}; if (GetClientRect(hwnd_, &client)) { client_w_ = client.right; client_h_ = client.bottom; }
    } else {
      ComPtr<IDXGIOutput> output;
      DXGI_OUTPUT_DESC desc{};
      if (SUCCEEDED(swapchain_->GetContainingOutput(&output)) && SUCCEEDED(output->GetDesc(&desc))) {
        client_w_ = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
        client_h_ = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;
      } else host::window_client_size(&client_w_, &client_h_);
    }
  } else {
    exclusive_entered_ = false;
    host::window_set_fullscreen(opts_.fullscreen);
    // Out of exclusive fullscreen into a window: its size from before (applied on the window's
    // thread at its next pump; WM_SIZE then resizes the buffers again).
    if (was_exclusive && !opts_.fullscreen && windowed_w_ > 0) host::window_set_client_size(windowed_w_, windowed_h_);
    RECT client{}; if (GetClientRect(hwnd_, &client)) { client_w_ = client.right; client_h_ = client.bottom; }
  }
  client_w_ = std::max(client_w_, 1); client_h_ = std::max(client_h_, 1);
  occluded_ = false;   // a present during the change said hidden: present for real again, not only test
  create_swapchain_targets(true);
  if (pick_scale() != scale_) {
    host::log("d3d12: fullscreen transition changes internal scale %d -> %d", scale_, pick_scale());
    drop_efb_copies(); create_efb();
  }
}

// Mirrors the Direct3D 11 backend (and Dolphin's CalculateTargetSize).
int D3D12Backend::pick_scale() const {
  constexpr int max_scale = 16384 / EFB_WIDTH;
  const int ssaa = std::clamp(opts_.ssaa, 1, 4);
  if (opts_.efb_scale > 0) return std::clamp(opts_.efb_scale * ssaa, 1, max_scale);
  float ww = (float)std::max(client_w_, 1), wh = (float)std::max(client_h_, 1);
  float aspect = output_aspect();
  float vw = ww, vh = ww / aspect;
  if (vh > wh) { vh = wh; vw = wh * aspect; }
  int s = std::max((int)std::ceil(vw / (480.0f * aspect)), (int)std::ceil(vh / 480.0f));
  return std::clamp(s * ssaa, 1, max_scale);
}

float D3D12Backend::output_aspect() const { return presented_aspect(opts_, client_w_, client_h_); }

void D3D12Backend::output_size(int* vw, int* vh) const {
  float ww = (float)std::max(client_w_, 1), wh = (float)std::max(client_h_, 1);
  float aspect = output_aspect();
  float w = ww, h = ww / aspect;
  if (h > wh) { h = wh; w = wh * aspect; }
  *vw = std::max(1, (int)w); *vh = std::max(1, (int)h);
}

void D3D12Backend::create_efb() {
  if (efb_color_) {
    wait_gpu();   // frames in flight still draw into the old targets
    for (auto& g : frame_garbage_) g.clear();
  }
  scale_ = pick_scale();
  efb_w_ = EFB_WIDTH * scale_; efb_h_ = EFB_HEIGHT * scale_;
  host::log("d3d12: internal resolution %dx%d (EFB x%d, window %dx%d)", efb_w_, efb_h_, scale_, client_w_, client_h_);
  efb_color_.Reset(); efb_depth_.Reset(); msaa_color_.Reset(); msaa_depth_.Reset();
  D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = (UINT64)efb_w_; rd.Height = (UINT)efb_h_; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
  rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  D3D12_CLEAR_VALUE cv{}; cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  fail(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&efb_color_)), "efb color");
  device_->CreateRenderTargetView(efb_color_.Get(), nullptr, rtv(RTV_EFB));
  rd.Format = DXGI_FORMAT_R32_TYPELESS; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
  D3D12_CLEAR_VALUE dv{}; dv.Format = DXGI_FORMAT_D32_FLOAT; dv.DepthStencil.Depth = 0.0f;
  fail(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_DEPTH_WRITE, &dv, IID_PPV_ARGS(&efb_depth_)), "efb depth");
  D3D12_DEPTH_STENCIL_VIEW_DESC dsvd{}; dsvd.Format = DXGI_FORMAT_D32_FLOAT; dsvd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
  device_->CreateDepthStencilView(efb_depth_.Get(), &dsvd, dsv(DSV_EFB));
  msaa_applied_ = opts_.msaa;
  msaa_samples_ = 1;
  for (UINT n = (UINT)std::min(opts_.msaa, 8); n > 1; n /= 2) {
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS qc{DXGI_FORMAT_R8G8B8A8_UNORM, n, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0};
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS qd{DXGI_FORMAT_D32_FLOAT, n, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &qc, sizeof qc)) && qc.NumQualityLevels &&
        SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &qd, sizeof qd)) && qd.NumQualityLevels) { msaa_samples_ = n; break; }
  }
  if (msaa_samples_ > 1 && !depth_resolve_pso_) {
    host::log("d3d12: MSAA off (no depth resolve pipeline)");
    msaa_samples_ = 1;
  }
  if (msaa_samples_ > 1) {
    D3D12_RESOURCE_DESC md = rd;
    md.SampleDesc.Count = msaa_samples_; md.Format = DXGI_FORMAT_R8G8B8A8_UNORM; md.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    fail(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &md, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&msaa_color_)), "msaa color");
    device_->CreateRenderTargetView(msaa_color_.Get(), nullptr, rtv(RTV_MSAA));
    md.Format = DXGI_FORMAT_R32_TYPELESS; md.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    fail(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &md, D3D12_RESOURCE_STATE_DEPTH_WRITE, &dv, IID_PPV_ARGS(&msaa_depth_)), "msaa depth");
    D3D12_DEPTH_STENCIL_VIEW_DESC mdv{}; mdv.Format = DXGI_FORMAT_D32_FLOAT; mdv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMS;
    device_->CreateDepthStencilView(msaa_depth_.Get(), &mdv, dsv(DSV_MSAA));
    host::log("d3d12: %ux MSAA", msaa_samples_);
  }
  efb_needs_clear_ = true;   // colour 0, depth 0, as Direct3D 11's create_efb (needs the command list)
}

// EFB copies are kept by guest address; frames in flight may still sample them.
void D3D12Backend::drop_efb_copies() {
  for (auto& entry : efb_copies_) if (entry.second.resource) frame_garbage_[slot_].push_back(entry.second.resource);
  efb_copies_.clear();
  texture_sets_.clear();
}

// Before anything reads the EFB: colour by the hardware resolve, depth by a pass that copies sample
// 0 (as Direct3D 11). Leaves the multisampled targets bound again.
void D3D12Backend::resolve_efb() {
  if (!msaa_on()) return;
  D3D12_RESOURCE_BARRIER b[3] = {
    transition(msaa_color_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE),
    transition(efb_color_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_DEST),
    transition(msaa_depth_.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
  list_->ResourceBarrier(3, b);
  list_->ResolveSubresource(efb_color_.Get(), 0, msaa_color_.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
  if (depth_resolve_pso_) {
    const uint32_t slot = reserve_srvs(1);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv_heap_->GetCPUDescriptorHandleForHeapStart(); cpu.ptr += (SIZE_T)slot * srv_size_;
    D3D12_SHADER_RESOURCE_VIEW_DESC v{}; v.Format = DXGI_FORMAT_R32_FLOAT; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
    v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    device_->CreateShaderResourceView(msaa_depth_.Get(), &v, cpu);
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = srv_heap_->GetGPUDescriptorHandleForHeapStart(); gpu.ptr += (UINT64)slot * srv_size_;
    D3D12_CPU_DESCRIPTOR_HANDLE depth = dsv(DSV_EFB);
    list_->OMSetRenderTargets(0, nullptr, FALSE, &depth);
    D3D12_VIEWPORT vp{0, 0, (float)efb_w_, (float)efb_h_, 0, 1};
    D3D12_RECT rect{0, 0, (LONG)efb_w_, (LONG)efb_h_};
    list_->RSSetViewports(1, &vp); list_->RSSetScissorRects(1, &rect);
    list_->SetPipelineState(depth_resolve_pso_.Get());
    list_->SetGraphicsRootSignature(blit_root_.Get());
    list_->SetGraphicsRootDescriptorTable(0, gpu);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list_->DrawInstanced(3, 1, 0, 0);
  }
  for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
  list_->ResourceBarrier(3, b);
  bind_efb_targets();
}

void D3D12Backend::bind_efb_targets() {
  D3D12_CPU_DESCRIPTOR_HANDLE target = rtv(msaa_on() ? RTV_MSAA : RTV_EFB);
  D3D12_CPU_DESCRIPTOR_HANDLE depth = dsv(msaa_on() ? DSV_MSAA : DSV_EFB);
  list_->OMSetRenderTargets(1, &target, FALSE, &depth);
}

void D3D12Backend::wait_fence(uint64_t value) {
  if (!value || fence_->GetCompletedValue() >= value) return;
  host::perf::Scope wait_cost(host::perf::Stage::Wait);
  fence_->SetEventOnCompletion(value, fence_event_);
  WaitForSingleObject(fence_event_, INFINITE);
}

// Everything submitted is finished on the GPU. Only between frames (the command list closed).
void D3D12Backend::wait_gpu() {
  ++fence_value_;
  queue_->Signal(fence_.Get(), fence_value_);
  wait_fence(fence_value_);
  if (present_queue_ && present_queue_ != queue_) {   // the beam's own
    ++fence_value_;
    present_queue_->Signal(fence_.Get(), fence_value_);
    wait_fence(fence_value_);
  }
}

// ---------------------------------------------------------------- shader compilation
bool D3D12Backend::load_shader_blob(const std::string& path, ComPtr<ID3DBlob>& blob) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
  if (n <= 0 || n > (16 << 20) || FAILED(D3DCreateBlob((SIZE_T)n, &blob))) { std::fclose(f); return false; }
  bool ok = std::fread(blob->GetBufferPointer(), 1, (size_t)n, f) == (size_t)n;
  std::fclose(f);
  if (!ok) blob.Reset();
  return ok;
}

static void write_cache_file(const std::string& path, const void* data, size_t size) {
  std::string temporary = path + "." + std::to_string(GetCurrentProcessId()) + ".d3d12.tmp";
  FILE* file = std::fopen(temporary.c_str(), "wb");
  if (!file) return;
  bool ok = std::fwrite(data, 1, size, file) == size;
  ok = std::fclose(file) == 0 && ok;
  if (ok) ok = MoveFileExA(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
  if (!ok) DeleteFileA(temporary.c_str());
}

void D3D12Backend::save_shader_blob(const std::string& path, ID3DBlob* blob) {
  write_cache_file(path, blob->GetBufferPointer(), blob->GetBufferSize());
}

// The same names, compiler and flags as Direct3D 11, so either backend reads the other's blobs.
bool D3D12Backend::compile_shaders(const PipeKey& key, const VSUid& vsu, const PSUid& psu, ComPtr<ID3DBlob>& vs, ComPtr<ID3DBlob>& ps) {
  char vs_name[64], ps_name[64];
  snprintf(vs_name, sizeof vs_name, "vs_%016llX.dxbc", (unsigned long long)key.vs);
  snprintf(ps_name, sizeof ps_name, "ps_%016llX.dxbc", (unsigned long long)key.ps);
  if (!vs && !load_shader_blob(opts_.shader_cache + "/" + vs_name, vs)) {
    std::string src = generate_vertex_shader(vsu);
    ComPtr<ID3DBlob> err;
    if (FAILED(D3DCompile(src.c_str(), src.size(), "vs", nullptr, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vs, &err))) {
      host::log("d3d12: vertex shader compile failed:\n%s", err ? (const char*)err->GetBufferPointer() : "?");
      return false;
    }
    save_shader_blob(opts_.shader_cache + "/" + vs_name, vs.Get());
  }
  if (!ps && !load_shader_blob(opts_.shader_cache + "/" + ps_name, ps)) {
    std::string src = generate_pixel_shader(psu);
    ComPtr<ID3DBlob> err;
    if (FAILED(D3DCompile(src.c_str(), src.size(), "ps", nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &err))) {
      host::log("d3d12: pixel shader compile failed:\n%s", err ? (const char*)err->GetBufferPointer() : "?");
      return false;
    }
    save_shader_blob(opts_.shader_cache + "/" + ps_name, ps.Get());
  }
  return vs && ps;
}

// Everything of a pipeline that is not the shaders (Melee Unlocked's describe_pipeline, with our
// input layout: a point's corner after Vertex::texmtx[7], as gx_d3d11.cpp). Free-threaded: the
// shader workers create pipelines too.
ComPtr<ID3D12PipelineState> D3D12Backend::create_pso(const PipeKey& key, ID3DBlob* vs, ID3DBlob* ps) {
  static const D3D12_INPUT_ELEMENT_DESC layout[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"COLOR", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 2, DXGI_FORMAT_R32G32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 3, DXGI_FORMAT_R32G32_FLOAT, 0, 56, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 4, DXGI_FORMAT_R32G32_FLOAT, 0, 64, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 5, DXGI_FORMAT_R32G32_FLOAT, 0, 72, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 6, DXGI_FORMAT_R32G32_FLOAT, 0, 80, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 7, DXGI_FORMAT_R32G32_FLOAT, 0, 88, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 96, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BLENDINDICES", 1, DXGI_FORMAT_R8G8B8A8_UINT, 0, 100, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    // Vertex::texmtx[7] at offset 104, and after it pad[0]: a point's corner (gx_core draws GX points as quads).
    {"BLENDINDICES", 2, DXGI_FORMAT_R8G8B8A8_UINT, 0, 104, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
  };
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
  pd.pRootSignature = root_.Get();
  pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
  pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
  pd.InputLayout = {layout, _countof(layout)};
  pd.SampleMask = UINT_MAX;
  // Blend
  const uint32_t bm = key.blend;
  const bool alpha_in_efb = key.pixel_format == 1;   // RGBA6_Z24
  static const D3D12_BLEND src_factors[] = {D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_DEST_COLOR, D3D12_BLEND_INV_DEST_COLOR,
                                            D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_DEST_ALPHA, D3D12_BLEND_INV_DEST_ALPHA};
  static const D3D12_BLEND dst_factors[] = {D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_SRC_COLOR, D3D12_BLEND_INV_SRC_COLOR,
                                            D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_DEST_ALPHA, D3D12_BLEND_INV_DEST_ALPHA};
  auto& rt = pd.BlendState.RenderTarget[0];
  D3D12_BLEND s = src_factors[bits(bm, 8, 3)], d = dst_factors[bits(bm, 5, 3)];
  if (!alpha_in_efb) {
    if (s == D3D12_BLEND_DEST_ALPHA) s = D3D12_BLEND_ONE;
    if (s == D3D12_BLEND_INV_DEST_ALPHA) s = D3D12_BLEND_ZERO;
    if (d == D3D12_BLEND_DEST_ALPHA) d = D3D12_BLEND_ONE;
    if (d == D3D12_BLEND_INV_DEST_ALPHA) d = D3D12_BLEND_ZERO;
  }
  rt.BlendEnable = bits(bm, 0, 1) != 0;
  rt.SrcBlend = s; rt.DestBlend = d; rt.BlendOp = bits(bm, 11, 1) ? D3D12_BLEND_OP_REV_SUBTRACT : D3D12_BLEND_OP_ADD;
  rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_ZERO; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
  rt.LogicOp = D3D12_LOGIC_OP_NOOP;
  rt.RenderTargetWriteMask = (UINT8)((bits(bm, 3, 1) ? (D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE) : 0) |
                                     (bits(bm, 4, 1) ? D3D12_COLOR_WRITE_ENABLE_ALPHA : 0));
  // Rasterizer
  static const D3D12_CULL_MODE cull_modes[] = {D3D12_CULL_MODE_NONE, D3D12_CULL_MODE_BACK, D3D12_CULL_MODE_FRONT, D3D12_CULL_MODE_BACK};
  pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  pd.RasterizerState.CullMode = cull_modes[key.cull & 3];
  pd.RasterizerState.FrontCounterClockwise = FALSE;
  pd.RasterizerState.DepthClipEnable = TRUE;
  // Depth (reversed range: GC near = 1.0)
  const uint32_t zm = key.zmode;
  static const D3D12_COMPARISON_FUNC cmp[] = {D3D12_COMPARISON_FUNC_NEVER, D3D12_COMPARISON_FUNC_GREATER, D3D12_COMPARISON_FUNC_EQUAL,
                                              D3D12_COMPARISON_FUNC_GREATER_EQUAL, D3D12_COMPARISON_FUNC_LESS, D3D12_COMPARISON_FUNC_NOT_EQUAL,
                                              D3D12_COMPARISON_FUNC_LESS_EQUAL, D3D12_COMPARISON_FUNC_ALWAYS};
  pd.DepthStencilState.DepthEnable = bits(zm, 0, 1) != 0;
  pd.DepthStencilState.DepthWriteMask = (bits(zm, 0, 1) && bits(zm, 4, 1)) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
  pd.DepthStencilState.DepthFunc = bits(zm, 0, 1) ? cmp[bits(zm, 1, 3)] : D3D12_COMPARISON_FUNC_ALWAYS;
  pd.PrimitiveTopologyType = key.topology == TOPO_LINE ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.DSVFormat = DXGI_FORMAT_D32_FLOAT;
  pd.SampleDesc.Count = std::max<UINT>(1, key.samples);
  ComPtr<ID3D12PipelineState> pso;
  if (FAILED(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)))) return nullptr;
  return pso;
}

Pipeline* D3D12Backend::add_pipeline(const PipeKey& key, ComPtr<ID3D12PipelineState> pso) {
  auto pipeline = std::make_unique<Pipeline>();
  pipeline->pso = std::move(pso);
  pipeline->topology = key.topology == TOPO_LINE ? D3D_PRIMITIVE_TOPOLOGY_LINELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  Pipeline* raw = pipeline.get();
  pipelines_[key] = std::move(pipeline);
  return raw;
}

// The ubershaders' PSO for this draw's fixed-function state, with its constants filled for the draw
// (execute_draw binds them at root parameter 4). Null until the bytecode is ready and the state's PSO
// is made, and for z-texture shaders (those draws wait for their own shaders anyway). The first time
// the bytecode is ready, a PSO is queued for every state the prewarmed pipelines use.
Pipeline* D3D12Backend::uber_pipeline(const PipeKey& key, const VSUid& vsu, const PSUid& psu, bool now) {
  if (!uber_code_ || uber_code_->state.load(std::memory_order_acquire) != 1 || uber_needs_depth_out(psu)) return nullptr;
  auto queue = [this](const PipeKey& k) {   // behind every pipeline a draw waits for (those go to the front)
    if (!pipelines_pending_.insert(k).second) return;
    ShaderJob job{}; job.key = k; job.uber = true;
    std::lock_guard<std::mutex> lk(shader_mutex_);
    shader_jobs_.push_back(std::move(job));
    shader_cv_.notify_one();
  };
  if (!uber_queued_known_) {
    uber_queued_known_ = true;
    std::unordered_set<PipeKey, PipeKeyHash> states;
    for (const auto& [k, p] : pipelines_)
      if (k.vs != kUberVS) states.insert(PipeKey{kUberVS, kUberPS, k.blend, k.zmode, k.cull, k.topology, k.pixel_format, k.samples});
    for (const PipeKey& k : states) if (!pipelines_.count(k)) queue(k);
    host::log("d3d12: ubershaders ready; %zu pipelines for the known blend/depth/cull states queued", states.size());
  }
  const PipeKey ukey{kUberVS, kUberPS, key.blend, key.zmode, key.cull, key.topology, key.pixel_format, key.samples};
  auto it = pipelines_.find(ukey);
  if (it == pipelines_.end() && now) {   // Ubershaders mode: a new state's PSO made here, once
    ComPtr<ID3D12PipelineState> pso = create_pso(ukey, uber_code_->vs.Get(), uber_code_->ps.Get());
    if (!pso) return nullptr;
    add_pipeline(ukey, std::move(pso));
    it = pipelines_.find(ukey);
  }
  if (it == pipelines_.end()) { queue(ukey); return nullptr; }
  fill_uber_constants(vsu, psu, uber_constants_);
  uber_draw_ = true;
  if (opts_.shader_mode == 2) ++uber_draws_;   // Hybrid's log line (in Ubershaders mode every draw is one)
  return it->second.get();
}

void D3D12Backend::shader_worker() {
  for (;;) {
    ShaderJob job;
    {
      std::unique_lock<std::mutex> lk(shader_mutex_);
      shader_cv_.wait(lk, [&] { return shader_quit_ || !shader_jobs_.empty(); });
      if (shader_quit_) return;
      job = shader_jobs_.front(); shader_jobs_.pop_front();
    }
    ShaderResult r; r.key = job.key; r.recipe = job.recipe; r.uber = job.uber;
    ComPtr<ID3DBlob> vs, ps;
    if (job.uber) {   // queued only once uber_code_ is ready
      r.pso = create_pso(job.key, uber_code_->vs.Get(), uber_code_->ps.Get());
      if (!r.pso) host::log("d3d12: ubershader pipeline creation failed (blend %X zmode %X cull %u)", job.key.blend, job.key.zmode, job.key.cull);
    } else if (compile_shaders(job.key, job.vsu, job.psu, vs, ps)) {
      r.pso = create_pso(job.key, vs.Get(), ps.Get());
      if (!r.pso) host::log("d3d12: pipeline creation failed (vs %016llX ps %016llX)", (unsigned long long)job.key.vs, (unsigned long long)job.key.ps);
    }
    { std::lock_guard<std::mutex> lk(shader_mutex_); shader_done_.push_back(std::move(r)); }
    shader_done_cv_.notify_all();
  }
}

void D3D12Backend::integrate_compiled_pipelines() {
  std::vector<ShaderResult> done;
  { std::lock_guard<std::mutex> lk(shader_mutex_); done.swap(shader_done_); }
  for (auto& r : done) {
    pipelines_pending_.erase(r.key);
    if (!r.pso || pipelines_.count(r.key)) continue;
    add_pipeline(r.key, std::move(r.pso));
    if (r.uber) continue;   // not a recipe: made again from the states the recipes hold
    if (pipeline_recipes_.size() < 16384) pipeline_recipes_.push_back(r.recipe);
  }
}

void D3D12Backend::start_shader_workers() {
  int workers = std::clamp((int)std::thread::hardware_concurrency() - 2, 2, 6);
  for (int i = 0; i < workers; ++i) shader_threads_.emplace_back([this] { shader_worker(); });
}

void D3D12Backend::stop_shader_workers() {
  { std::lock_guard<std::mutex> lk(shader_mutex_); shader_quit_ = true; }
  shader_cv_.notify_all();
  for (auto& t : shader_threads_) t.join();
  shader_threads_.clear();
}

// While the real shaders compile, draw with a generic pipeline (position, vertex colour, texture 0)
// instead of dropping the draw, as the Direct3D 11 backend does (the same shaders).
Pipeline* D3D12Backend::fallback_pipeline(const PipeKey& key, const DrawCall& dc, D3D12_PRIMITIVE_TOPOLOGY topology) {
  (void)topology;
  const bool textured = (dc.xf_regs[0x3F] & 15) != 0 && (dc.components & VB_HAS_UV0);
  const bool colored = (dc.components & VB_HAS_COL0) != 0;
  FallbackKey fk{key.blend, key.zmode, key.cull, key.topology, key.pixel_format, key.samples, (uint32_t)textured | ((uint32_t)colored << 1)};
  auto it = fallback_pipelines_.find(fk);
  if (it != fallback_pipelines_.end()) return it->second.get();
  static const char* vs_src = R"(
cbuffer VSBlock : register(b0) {
float4 projection[4]; float4 depthparams; float4 viewparams; float4 pointparams; float4 materials[4]; float4 lights[40];
float4 texmatrices[24]; float4 transformmatrices[64]; float4 normalmatrices[32]; float4 posttransformmatrices[64]; };
struct VS_OUTPUT { float4 pos : SV_Position; float4 color : COLOR0; float2 uv : TEXCOORD0; };
VS_OUTPUT main(float3 rawpos : POSITION, float3 rawnorm0 : NORMAL0, float4 color0 : COLOR0, float4 color1 : COLOR1,
  float2 rawtex0 : TEXCOORD0, float2 rawtex1 : TEXCOORD1, float2 rawtex2 : TEXCOORD2, float2 rawtex3 : TEXCOORD3,
  float2 rawtex4 : TEXCOORD4, float2 rawtex5 : TEXCOORD5, float2 rawtex6 : TEXCOORD6, float2 rawtex7 : TEXCOORD7,
  uint4 blend_indices : BLENDINDICES, uint4 blend_indices2 : BLENDINDICES1) {
  VS_OUTPUT o;
  int posmtx = int(blend_indices.x);
  float4 rawpos4 = float4(rawpos, 1.0);
  float4 pos = float4(dot(transformmatrices[posmtx], rawpos4), dot(transformmatrices[posmtx+1], rawpos4), dot(transformmatrices[posmtx+2], rawpos4), 1);
  o.pos = float4(dot(projection[0], pos), dot(projection[1], pos), dot(projection[2], pos), dot(projection[3], pos));
  o.color = COLOR_EXPR;
  float4 coord = float4(rawtex0, 1.0, 1.0);
  o.uv = float2(dot(coord, texmatrices[0]), dot(coord, texmatrices[1]));
  o.pos.z = o.pos.w * depthparams.x - o.pos.z * depthparams.y;
  o.pos.xy *= sign(depthparams.zw * float2(-1.0, 1.0));
  o.pos.xy = o.pos.xy + o.pos.w * depthparams.zw;
  if (o.pos.w == 1.0) { o.pos.xy = round(o.pos.xy * viewparams.xy) * viewparams.zw; }
  return o;
})";
  static const char* ps_src = R"(
SamplerState samp[8] : register(s0); Texture2D Tex[8] : register(t0);
void main(out float4 ocol0 : SV_Target0, in float4 rawpos : SV_Position, in float4 color : COLOR0, in float2 uv : TEXCOORD0) {
  float4 c = color;
  TEX_EXPR
  if (c.a <= 0.0) discard;
  ocol0 = c;
})";
  std::string vs = vs_src, ps = ps_src;
  vs.replace(vs.find("COLOR_EXPR"), 10, colored ? "color0" : "float4(1.0, 1.0, 1.0, 1.0)");
  ps.replace(ps.find("TEX_EXPR"), 8, textured ? "c *= Tex[0].Sample(samp[0], uv);" : "");
  ComPtr<ID3DBlob> vsb, psb, err;
  if (FAILED(D3DCompile(vs.c_str(), vs.size(), "fallback_vs", nullptr, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vsb, &err)) ||
      FAILED(D3DCompile(ps.c_str(), ps.size(), "fallback_ps", nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psb, &err))) {
    host::log("d3d12: fallback shader compile failed: %s", err ? (const char*)err->GetBufferPointer() : "?");
    fallback_pipelines_[fk] = nullptr; return nullptr;
  }
  ComPtr<ID3D12PipelineState> pso = create_pso(key, vsb.Get(), psb.Get());
  if (!pso) { fallback_pipelines_[fk] = nullptr; return nullptr; }
  auto pipeline = std::make_unique<Pipeline>();
  pipeline->pso = std::move(pso);
  pipeline->topology = key.topology == TOPO_LINE ? D3D_PRIMITIVE_TOPOLOGY_LINELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  Pipeline* raw = pipeline.get();
  fallback_pipelines_[fk] = std::move(pipeline);
  return raw;
}

Pipeline* D3D12Backend::get_pipeline(const DrawCall& dc, uint32_t topo_type, D3D12_PRIMITIVE_TOPOLOGY topology) {
  const uint64_t owner = backend_id_ ^ ((uint64_t)msaa_samples_ << 40);   // a cached pipeline is for one sample count
  if (dc.cached_pipeline && dc.cached_pipeline_owner == owner) { ++g_pipe_hits; return (Pipeline*)dc.cached_pipeline; }
  Stopwatch sw;
  VSUid vsu = make_vs_uid(dc);
  PSUid psu = make_ps_uid(dc);
  uint64_t vh = vsu.hash(), ph = psu.hash();
  PipeKey key{vh, ph, dc.bp.blendmode() & 0xFFFF, dc.bp.zmode() & 0x1F, dc.bp.cullmode(), topo_type, dc.bp.zcontrol() & 7, msaa_samples_};
  g_prof[6] += sw.lap(); ++g_pipe_lookups;
  if (uber_only() && !(dc.bp.ztex2() & 12))   // Ubershaders mode
    if (Pipeline* u = uber_pipeline(key, vsu, psu, true)) return u;
  auto it = pipelines_.find(key);
  g_prof[7] += sw.lap();
  if (it != pipelines_.end()) { dc.cached_pipeline_owner = owner; dc.cached_pipeline = it->second.get(); return it->second.get(); }
  PipelineRecipe recipe{}; recipe.topology = topo_type; recipe.components = dc.components;
  recipe.bp = dc.bp; std::memcpy(recipe.xf, dc.xf_regs, sizeof(recipe.xf));
  if (!prewarming_ && !shader_threads_.empty()) {
    if (pipelines_pending_.insert(key).second) {
      ++g_pipe_creates;
      std::lock_guard<std::mutex> lk(shader_mutex_);
      shader_jobs_.push_front(ShaderJob{key, vsu, psu, recipe});
      shader_cv_.notify_one();
    }
    const bool exact = capturing_efb_ || (dc.bp.ztex2() & 12);
    while (shader_wait_budget_us_ > 0 || exact) {
      Stopwatch wait_sw;
      {
        std::unique_lock<std::mutex> lk(shader_mutex_);
        host::perf::Scope wait_cost(host::perf::Stage::Wait);
        shader_done_cv_.wait_for(lk, std::chrono::microseconds(exact ? 2000 : std::min(shader_wait_budget_us_, 2000)), [&] { return !shader_done_.empty(); });
      }
      shader_wait_budget_us_ -= (int)(wait_sw.lap() * 1e6);
      integrate_compiled_pipelines();
      auto ready = pipelines_.find(key);
      if (ready != pipelines_.end()) { dc.cached_pipeline_owner = owner; dc.cached_pipeline = ready->second.get(); return ready->second.get(); }
      if (!pipelines_pending_.count(key)) break;   // compile failure
    }
    if (Pipeline* u = uber_pipeline(key, vsu, psu)) return u;
    ++g_pipe_skips;
    return fallback_pipeline(key, dc, topology);
  }
  ++g_pipe_creates;
  ComPtr<ID3DBlob>& vs = vs_blobs_[vh];
  ComPtr<ID3DBlob>& ps = ps_blobs_[ph];
  if (!compile_shaders(key, vsu, psu, vs, ps)) return nullptr;
  ComPtr<ID3D12PipelineState> pso = create_pso(key, vs.Get(), ps.Get());
  if (!pso) return nullptr;
  Pipeline* pipeline = add_pipeline(key, std::move(pso));
  if (!prewarming_ && pipeline_recipes_.size() < 4096) pipeline_recipes_.push_back(recipe);
  dc.cached_pipeline_owner = owner; dc.cached_pipeline = pipeline;
  return pipeline;
}

// ---------------------------------------------------------------- textures
TextureEntry* D3D12Backend::get_texture(const TextureRef& t) {
  auto ec = efb_copies_.find(t.addr);
  if (ec != efb_copies_.end() && ec->second.resource) {
    const auto g = copy_guards_.find(t.addr);
    if (g != copy_guards_.end() && !copy_still_valid(g->second.data(), (uint32_t)g->second.size(), t.data ? &t.data->image : nullptr)) {
      host::log("d3d12: EFB copy at %08X replaced by other data in memory; drawing that texture instead", t.addr);
      frame_garbage_[slot_].push_back(ec->second.resource);
      efb_copies_.erase(ec);
      copy_guards_.erase(g);
      copy_dests_.erase(t.addr);
      texture_sets_.clear();
      return get_texture(t);
    }
    ec->second.last_used = frame_counter_;
    if (copy_dests_.count(t.addr)) ++g_efb_tex_hit;
    return &ec->second;
  }
  // An address the game has copied the EFB into, being sampled without the copy being found.
  if (copy_dests_.count(t.addr)) ++g_efb_tex_miss;
  if (!t.data) return nullptr;
  const uint32_t meta[] = {t.width, t.height, t.format, t.mip_levels, t.tlut_format};
  uint64_t key = t.data->hash ^ hash_bytes(meta, sizeof meta);
  auto it = textures_.find(key);
  if (it != textures_.end()) { it->second.last_used = frame_counter_; return &it->second; }

  // How many levels decode (as Direct3D 11: at most 16, stopping at a zero size).
  uint32_t levels = 0;
  for (uint32_t lw = t.width, lh = t.height; levels < std::max(1u, t.mip_levels) && levels < 16 && lw && lh; ++levels) {
    lw = std::max(1u, lw / 2); lh = std::max(1u, lh / 2);
  }
  if (!levels) return nullptr;
  TextureEntry e;
  e.width = t.width; e.height = t.height; e.levels = levels; e.last_used = frame_counter_;
  D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = t.width; rd.Height = t.height; rd.DepthOrArraySize = 1;
  rd.MipLevels = (UINT16)levels; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
  if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&e.resource)))) {
    host::log("d3d12: texture creation failed (%ux%u fmt %u)", t.width, t.height, t.format);
    return nullptr;
  }
  // Each level decoded (paletted formats through the snapshot's TLUT copy) and copied through the upload ring.
  const uint8_t* level_src = t.data->image.data();
  uint32_t lw = t.width, lh = t.height;
  for (uint32_t l = 0; l < levels; ++l) {
    decode_texture(level_src, lw, lh, t.format, t.data->palette.data(), t.tlut_format, decode_scratch_);
    const uint8_t* rgba = decode_scratch_.data();
    const uint32_t pitch = (lw * 4 + 255) & ~255u;
    uint8_t* cpu; D3D12_GPU_VIRTUAL_ADDRESS gpu;
    if (!upload_ring_.alloc((size_t)pitch * lh, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, &cpu, &gpu)) {
      // No memory for the upload: a texture with levels missing must not enter the cache. Copies
      // recorded for its earlier levels still name it, so it waits for this frame to finish.
      host::log("d3d12: no upload memory for a %ux%u texture", t.width, t.height);
      frame_garbage_[slot_].push_back(e.resource);
      return nullptr;
    }
    for (uint32_t y = 0; y < lh; ++y) std::memcpy(cpu + (size_t)y * pitch, rgba + (size_t)y * lw * 4, (size_t)lw * 4);
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = e.resource.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = l;
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = upload_ring_.resource(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = gpu - upload_ring_.resource()->GetGPUVirtualAddress();
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = lw; src.PlacedFootprint.Footprint.Height = lh;
    src.PlacedFootprint.Footprint.Depth = 1; src.PlacedFootprint.Footprint.RowPitch = pitch;
    list_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    level_src += texture_level_bytes(lw, lh, t.format);
    lw = std::max(1u, lw / 2); lh = std::max(1u, lh / 2);
  }
  D3D12_RESOURCE_BARRIER b = transition(e.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  list_->ResourceBarrier(1, &b);
  auto inserted = textures_.emplace(key, std::move(e));
  return &inserted.first->second;
}

// Recorded descriptor tables stay valid until the GPU finishes this frame: a full heap is replaced,
// never wrapped, and the old one kept until this slot comes round again.
void D3D12Backend::rotate_heap(D3D12_DESCRIPTOR_HEAP_TYPE type) {
  const bool sampler = type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
  auto& heap = sampler ? sampler_heap_ : srv_heap_;
  descriptor_garbage_[slot_].push_back(heap);
  D3D12_DESCRIPTOR_HEAP_DESC desc = heap->GetDesc();
  ComPtr<ID3D12DescriptorHeap> replacement;
  check(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&replacement)), "descriptor heap rollover");
  heap = std::move(replacement);
  if (sampler) { sampler_sets_.clear(); sampler_cursor_ = 0; }
  else { srv_cursor_ = 0; texture_sets_.clear(); }
  ID3D12DescriptorHeap* heaps[] = {srv_heap_.Get(), sampler_heap_.Get()};
  list_->SetDescriptorHeaps(2, heaps);
}

uint32_t D3D12Backend::reserve_srvs(uint32_t count) {
  if (srv_cursor_ + count > SRV_HEAP_SIZE) rotate_heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  uint32_t base = srv_cursor_; srv_cursor_ += count;
  return base;
}

// One view of the EFB (colour, or depth as R32_FLOAT) for the blit.
D3D12_GPU_DESCRIPTOR_HANDLE D3D12Backend::srv_for(ID3D12Resource* resource, bool depth) {
  const uint32_t slot = reserve_srvs(1);
  D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv_heap_->GetCPUDescriptorHandleForHeapStart(); cpu.ptr += (SIZE_T)slot * srv_size_;
  D3D12_SHADER_RESOURCE_VIEW_DESC v{};
  v.Format = depth ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
  v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  v.Texture2D.MipLevels = 1;
  device_->CreateShaderResourceView(resource, &v, cpu);
  D3D12_GPU_DESCRIPTOR_HANDLE gpu = srv_heap_->GetGPUDescriptorHandleForHeapStart(); gpu.ptr += (UINT64)slot * srv_size_;
  return gpu;
}

D3D12_GPU_DESCRIPTOR_HANDLE D3D12Backend::bind_textures(const DrawCall& dc) {
  TextureSetKey resources{};
  for (int i = 0; i < 8; ++i) {
    if (!dc.textures[i].used) continue;
    TextureEntry* e = get_texture(dc.textures[i]);
    resources[i] = e ? e->resource.Get() : nullptr;
  }
  auto existing = texture_sets_.find(resources);
  uint32_t base;
  if (existing != texture_sets_.end()) base = existing->second;
  else {
    base = reserve_srvs(8);
    texture_sets_[resources] = base;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv_heap_->GetCPUDescriptorHandleForHeapStart();
    for (int i = 0; i < 8; ++i) {
      D3D12_CPU_DESCRIPTOR_HANDLE h = cpu; h.ptr += (SIZE_T)(base + i) * srv_size_;
      D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
      sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;   // a missing texture: an empty view, which reads 0
      sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
      sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
      sd.Texture2D.MipLevels = resources[i] ? (UINT)-1 : 1u;
      device_->CreateShaderResourceView(resources[i], &sd, h);
    }
  }
  D3D12_GPU_DESCRIPTOR_HANDLE g = srv_heap_->GetGPUDescriptorHandleForHeapStart();
  g.ptr += (UINT64)base * srv_size_;
  return g;
}

D3D12_GPU_DESCRIPTOR_HANDLE D3D12Backend::bind_samplers(const DrawCall& dc) {
  SamplerSetKey key{};
  for (int i = 0; i < 8; ++i) {
    key.mode0[i] = dc.textures[i].used ? dc.textures[i].mode0 : 0;
    key.mode1[i] = dc.textures[i].used ? dc.textures[i].mode1 : 0;
  }
  key.anisotropy = (uint32_t)std::clamp(opts_.anisotropy, 1, 16);
  auto it = sampler_sets_.find(key);
  uint32_t base;
  if (it != sampler_sets_.end()) base = it->second;
  else {
    if (sampler_cursor_ + 8 > SAMPLER_HEAP_SIZE) rotate_heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    base = sampler_cursor_; sampler_cursor_ += 8;
    sampler_sets_[key] = base;
    for (int i = 0; i < 8; ++i) {
      const uint32_t m0 = key.mode0[i], m1 = key.mode1[i];
      static const D3D12_TEXTURE_ADDRESS_MODE wrap[] = {D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_WRAP, D3D12_TEXTURE_ADDRESS_MODE_MIRROR, D3D12_TEXTURE_ADDRESS_MODE_WRAP};
      D3D12_SAMPLER_DESC sd{};
      sd.AddressU = wrap[bits(m0, 0, 2)]; sd.AddressV = wrap[bits(m0, 2, 2)]; sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
      const bool mag_linear = bits(m0, 4, 1) != 0;
      const uint32_t minf = bits(m0, 5, 3);
      const bool min_linear = (minf & 4) != 0;
      const uint32_t mip = minf & 3;   // 0 none, 1 point, 2 linear
      D3D12_FILTER_TYPE mn = min_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
      D3D12_FILTER_TYPE mg = mag_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
      D3D12_FILTER_TYPE mp = mip == 2 ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
      sd.Filter = D3D12_ENCODE_BASIC_FILTER(mn, mg, mp, D3D12_FILTER_REDUCTION_TYPE_STANDARD);
      if (key.anisotropy > 1 && min_linear && mag_linear) sd.Filter = D3D12_FILTER_ANISOTROPIC;
      sd.MipLODBias = (float)(int32_t)sbits(m0, 9, 8) / 32.0f;
      sd.MinLOD = bits(m1, 0, 8) / 16.0f;
      sd.MaxLOD = mip ? bits(m1, 8, 8) / 16.0f : 0.0f;
      sd.MaxAnisotropy = key.anisotropy;
      sd.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
      D3D12_CPU_DESCRIPTOR_HANDLE h = sampler_heap_->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)(base + i) * sampler_size_;
      device_->CreateSampler(&sd, h);
    }
  }
  D3D12_GPU_DESCRIPTOR_HANDLE g = sampler_heap_->GetGPUDescriptorHandleForHeapStart();
  g.ptr += (UINT64)base * sampler_size_;
  return g;
}

// ---------------------------------------------------------------- draws
void D3D12Backend::execute_draw(const DrawCall& dc, const DrawPlan& plan) {
  Stopwatch sw;
  ++g_prof_draws;
  uber_draw_ = false;
  Pipeline* pipeline = get_pipeline(dc, plan.topo_type, plan.topology);
  g_prof[3] += sw.lap();
  if (!pipeline || !pipeline->pso) return;
  // Root parameter 4 (b2): the ubershaders' block for their draws; any other draw's shaders never read
  // it, and it points at that draw's pixel constants so it is never left unset.
  D3D12_GPU_VIRTUAL_ADDRESS uber_constants = plan.ps_constants;
  if (uber_draw_) {
    uint8_t* cpu = nullptr;
    if (!constant_ring_.alloc((sizeof(UberConstants) + 255) & ~size_t(255), 256, &cpu, &uber_constants)) return;
    std::memcpy(cpu, &uber_constants_, sizeof uber_constants_);
  }
  D3D12_GPU_DESCRIPTOR_HANDLE srvs = bind_textures(dc);
  D3D12_GPU_DESCRIPTOR_HANDLE samps = bind_samplers(dc);
  g_prof[4] += sw.lap();

  // Viewport / scissor (identical arithmetic to the other backends).
  const float* vp = (const float*)&dc.xf_regs[0x1A];
  float s = (float)scale_;
  float X = (vp[3] - vp[0] - 342.0f) * s, Y = (vp[4] + vp[1] - 342.0f) * s, W = 2.0f * vp[0] * s, H = -2.0f * vp[1] * s;
  if (W < 0) { X += W; W = -W; }
  if (H < 0) { Y += H; H = -H; }
  float min_depth = 1.0f - vp[5] / 16777216.0f, max_depth = 1.0f - (vp[5] - vp[2]) / 16777216.0f;
  min_depth = std::clamp(min_depth, 0.0f, 1.0f); max_depth = std::clamp(max_depth, 0.0f, 1.0f);
  if (max_depth < min_depth) std::swap(min_depth, max_depth);
  uint32_t tl = dc.bp.reg[BP_SCISSORTL], br = dc.bp.reg[BP_SCISSORBR], so = dc.bp.reg[BP_SCISSOROFFSET];
  int xoff = (int)bits(so, 0, 10) * 2 - 342, yoff = (int)bits(so, 10, 10) * 2 - 342;
  int sl = (int)bits(tl, 12, 12) - xoff - 342, st = (int)bits(tl, 0, 12) - yoff - 342;
  int sr = (int)bits(br, 12, 12) - xoff - 341, sb = (int)bits(br, 0, 12) - yoff - 341;
  sl = std::clamp(sl, 0, EFB_WIDTH); sr = std::clamp(sr, 0, EFB_WIDTH); st = std::clamp(st, 0, EFB_HEIGHT); sb = std::clamp(sb, 0, EFB_HEIGHT);
  if (sr <= sl || sb <= st) return;
  D3D12_VIEWPORT viewport{X, Y, std::max(W, 1.0f), std::max(H, 1.0f), min_depth, max_depth};
  D3D12_RECT scissor{(LONG)(sl * scale_), (LONG)(st * scale_), (LONG)(sr * scale_), (LONG)(sb * scale_)};

  list_->SetPipelineState(pipeline->pso.Get());
  list_->SetGraphicsRootSignature(root_.Get());
  list_->SetGraphicsRootConstantBufferView(0, plan.vs_constants);
  list_->SetGraphicsRootConstantBufferView(1, plan.ps_constants);
  list_->SetGraphicsRootDescriptorTable(2, srvs);
  list_->SetGraphicsRootDescriptorTable(3, samps);
  list_->SetGraphicsRootConstantBufferView(4, uber_constants);
  list_->RSSetViewports(1, &viewport);
  list_->RSSetScissorRects(1, &scissor);
  list_->IASetPrimitiveTopology(pipeline->topology);
  list_->DrawIndexedInstanced(plan.index_count, 1, plan.first_index, (INT)plan.base_vertex, 0);
  g_prof[5] += sw.lap();
}

void D3D12Backend::clear_efb(const EfbCopy& c) {
  float s = (float)scale_;
  D3D12_RECT r{(LONG)(c.src_x * s), (LONG)(c.src_y * s), (LONG)((c.src_x + c.src_w) * s), (LONG)((c.src_y + c.src_h) * s)};
  r.right = std::min<LONG>(r.right, efb_w_); r.bottom = std::min<LONG>(r.bottom, efb_h_);
  if (r.right <= r.left || r.bottom <= r.top) return;
  const uint32_t clear_colour = c.clear_color;
  const float color[4] = {((clear_colour >> 16) & 0xFF) / 255.0f, ((clear_colour >> 8) & 0xFF) / 255.0f,
                          (clear_colour & 0xFF) / 255.0f, ((clear_colour >> 24) & 0xFF) / 255.0f};
  list_->ClearRenderTargetView(rtv(msaa_on() ? RTV_MSAA : RTV_EFB), color, 1, &r);
  list_->ClearDepthStencilView(dsv(msaa_on() ? DSV_MSAA : DSV_EFB), D3D12_CLEAR_FLAG_DEPTH, 1.0f - (float)c.clear_z / 16777215.0f, 0, 1, &r);
}

// One full-screen triangle through the blit shader. The caller has set the render target, viewport
// and scissor; the source is in PIXEL_SHADER_RESOURCE. Point sampling in CRT mode, as Direct3D 11.
void D3D12Backend::blit(D3D12_GPU_DESCRIPTOR_HANDLE src, const float rect[16]) {
  list_->SetPipelineState(opts_.crt ? blit_point_pso_.Get() : blit_pso_.Get());
  list_->SetGraphicsRootSignature(blit_root_.Get());
  list_->SetGraphicsRootDescriptorTable(0, src);
  list_->SetGraphicsRoot32BitConstants(1, 16, rect, 0);
  list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  list_->DrawInstanced(3, 1, 0, 0);
}

// EFB -> texture at a guest address. Kept at the internal resolution, like Dolphin's scaled EFB copies.
void D3D12Backend::execute_copy(const EfbCopy& c) {
  resolve_efb();
  uint32_t w = c.src_w, h = c.src_h;
  if (c.half_scale) { w = std::max(1u, w / 2); h = std::max(1u, h / 2); }
  uint32_t sw = w * scale_, sh = h * scale_;
  if (copy_dests_.insert(c.dest_addr).second)
    host::log("efb copy: new destination %08X, %ux%u from (%u,%u) %ux%u, half %d, y_scale %.3f, format %u",
              c.dest_addr, sw, sh, c.src_x, c.src_y, c.src_w, c.src_h, (int)c.half_scale, c.y_scale, c.format);
  TextureEntry& e = efb_copies_[c.dest_addr];
  copy_guards_[c.dest_addr].assign(c.guard, c.guard + c.guard_len);
  // Melee's EFB is RGB8: a copy from it is opaque on hardware, so those go through the blit with
  // alpha forced to 1 (as Direct3D 11 and Melee Unlocked's renderer).
  const bool opaque = !c.efb_alpha && !c.is_depth;
  const bool use_blit = c.half_scale || opaque || c.is_depth;
  ID3D12Resource* source = c.is_depth ? efb_depth_.Get() : efb_color_.Get();
  const D3D12_RESOURCE_STATES source_rest = c.is_depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET;
  const D3D12_RESOURCE_STATES source_state = use_blit ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COPY_SOURCE;
  const D3D12_RESOURCE_STATES dest_state = use_blit ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_COPY_DEST;
  bool fresh = false;
  if (!e.resource || e.width != sw || e.height != sh) {
    if (e.resource) { frame_garbage_[slot_].push_back(e.resource); texture_sets_.clear(); }
    e.resource.Reset();
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = sw; rd.Height = sh; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, dest_state, nullptr, IID_PPV_ARGS(&e.resource)))) {
      host::log("d3d12: EFB copy texture %ux%u failed", sw, sh);
      efb_copies_.erase(c.dest_addr);
      return;
    }
    e.width = sw; e.height = sh;
    fresh = true;
  }
  e.last_used = frame_counter_;
  D3D12_RESOURCE_BARRIER before[2] = {transition(source, source_rest, source_state),
                                      transition(e.resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, dest_state)};
  list_->ResourceBarrier(fresh ? 1 : 2, before);
  if (use_blit) {
    const D3D12_GPU_DESCRIPTOR_HANDLE src = srv_for(source, c.is_depth);
    D3D12_CPU_DESCRIPTOR_HANDLE target = rtv(RTV_COPY);
    device_->CreateRenderTargetView(e.resource.Get(), nullptr, target);
    list_->OMSetRenderTargets(1, &target, FALSE, nullptr);
    D3D12_VIEWPORT vp{0, 0, (float)sw, (float)sh, 0, 1};
    D3D12_RECT sc{0, 0, (LONG)sw, (LONG)sh};
    list_->RSSetViewports(1, &vp);
    list_->RSSetScissorRects(1, &sc);
    const float rect[16] = {(float)c.src_w / EFB_WIDTH, (float)c.src_h / EFB_HEIGHT, (float)c.src_x / EFB_WIDTH, (float)c.src_y / EFB_HEIGHT,
                            0, 0, 0, 0, 1.0f, 1.0f, 0, 0, 1.0f, 1.0f, 1.0f, c.is_depth ? -2.0f : (opaque ? -1.0f : 0.0f)};
    blit(src, rect);
  } else {
    D3D12_BOX box{c.src_x * (UINT)scale_, c.src_y * (UINT)scale_, 0, (c.src_x + c.src_w) * (UINT)scale_, (c.src_y + c.src_h) * (UINT)scale_, 1};
    box.right = std::min<UINT>(box.right, (UINT)efb_w_); box.bottom = std::min<UINT>(box.bottom, (UINT)efb_h_);
    if (box.right > box.left && box.bottom > box.top) {
      D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = e.resource.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = efb_color_.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      list_->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
    }
  }
  D3D12_RESOURCE_BARRIER after[2] = {transition(source, source_state, source_rest),
                                     transition(e.resource.Get(), dest_state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
  list_->ResourceBarrier(2, after);
  bind_efb_targets();   // execute_draw sets viewport and scissor per draw
}

void D3D12Backend::present_efb(const EfbCopy& c) {
  resolve_efb();
  // Groovy MiSTer output: the display copy's rectangle to a readback buffer, read once the frame is
  // finished on the GPU (submit_frame), whether or not the window can be seen.
  tapped_ = false;
  bool efb_copy_source = false;
  if (PresentPacer* pacer = present_pacer(); pacer && pacer->wants_pixels()) {
    const UINT x = std::min<UINT>(c.src_x * scale_, (UINT)efb_w_ - 1), y = std::min<UINT>(c.src_y * scale_, (UINT)efb_h_ - 1);
    const UINT w = std::min<UINT>(std::max<UINT>(c.src_w, 1) * scale_, (UINT)efb_w_ - x);
    const UINT h = std::min<UINT>(std::max<UINT>(c.src_h, 1) * scale_, (UINT)efb_h_ - y);
    if (!tap_readback_ || tap_w_ != w || tap_h_ != h) {
      if (tap_readback_) frame_garbage_[slot_].push_back(tap_readback_);
      tap_readback_.Reset();
      tap_w_ = w; tap_h_ = h;
      tap_pitch_ = (w * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(UINT)(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
      D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
      D3D12_RESOURCE_DESC rd{};
      rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = (UINT64)tap_pitch_ * h; rd.Height = 1; rd.DepthOrArraySize = 1;
      rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tap_readback_))))
        tap_readback_.Reset();
    }
    if (tap_readback_) {
      D3D12_RESOURCE_BARRIER b = transition(efb_color_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list_->ResourceBarrier(1, &b);
      efb_copy_source = true;
      D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = tap_readback_.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      dst.PlacedFootprint.Offset = 0;
      dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      dst.PlacedFootprint.Footprint.Width = w; dst.PlacedFootprint.Footprint.Height = h;
      dst.PlacedFootprint.Footprint.Depth = 1; dst.PlacedFootprint.Footprint.RowPitch = tap_pitch_;
      D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = efb_color_.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      D3D12_BOX box{x, y, 0, x + w, y + h, 1};
      list_->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
      tapped_ = true;
    }
  }
  // The beam simulator: into a picture nothing is scanning (beam_presenter_ shows it).
  const int beam_into = beam_n_ ? beam_into_ >= 0 ? beam_into_ : beam_presenter_.schedule.compose_target() : -1;
  const UINT bb = beam_into >= 0 ? 0 : swapchain_->GetCurrentBackBufferIndex();   // with the beam the swap chain is its thread's
  ID3D12Resource* out = beam_into >= 0 ? beam_img_[beam_into].Get() : backbuffers_[bb].Get();
  const D3D12_RESOURCE_STATES out_rest = beam_into >= 0 ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_PRESENT;
  D3D12_RESOURCE_BARRIER before[2] = {
    transition(out, out_rest, D3D12_RESOURCE_STATE_RENDER_TARGET),
    transition(efb_color_.Get(), efb_copy_source ? D3D12_RESOURCE_STATE_COPY_SOURCE : D3D12_RESOURCE_STATE_RENDER_TARGET,
               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
  list_->ResourceBarrier(2, before);
  D3D12_CPU_DESCRIPTOR_HANDLE target = beam_into >= 0 ? rtv(RTV_BEAM + (UINT)beam_into) : rtv(bb);
  list_->OMSetRenderTargets(1, &target, FALSE, nullptr);
  const float border[4] = {0, 0, 0, 1};   // letterbox/pillarbox bars
  list_->ClearRenderTargetView(target, border, 0, nullptr);
  if (opts_.widescreen != widescreen_sent_) { widescreen_sent_ = opts_.widescreen; slippi::request_widescreen(opts_.widescreen); }
  float aspect = output_aspect();
  float ww = (float)client_w_, wh = (float)client_h_;
  float vw = ww, vh = ww / aspect;
  if (vh > wh) { vh = wh; vw = wh * aspect; }
  D3D12_VIEWPORT vp{(ww - vw) * 0.5f, (wh - vh) * 0.5f, vw, vh, 0, 1};
  D3D12_RECT sc{0, 0, client_w_, client_h_};
  pic_rect_[0] = vp.TopLeftX; pic_rect_[1] = vp.TopLeftY; pic_rect_[2] = vp.Width; pic_rect_[3] = vp.Height;   // the beam's scan
  list_->RSSetViewports(1, &vp);
  list_->RSSetScissorRects(1, &sc);
  float rect[16] = {(float)c.src_w / EFB_WIDTH, (float)c.src_h / EFB_HEIGHT, (float)c.src_x / EFB_WIDTH, (float)c.src_y / EFB_HEIGHT,
                    1.0f / std::max((float)efb_w_, 1.0f), 1.0f / std::max((float)efb_h_, 1.0f), 0.0f, 0.0f,
                    1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f};
  // Averaging box when the rendered image is larger than the output.
  rect[8] = (float)std::clamp((int)std::lround((double)c.src_w * scale_ / std::max(vw, 1.0f)), 1, 4);
  rect[9] = (float)std::clamp((int)std::lround((double)c.src_h * scale_ / std::max(vh, 1.0f)), 1, 4);
  if (opts_.deflicker) rect[10] = 1.0f / EFB_HEIGHT;
  blit(srv_for(efb_color_.Get(), false), rect);
  // The ping display in the black bar at the left (gx_osd.h): its pictures, pixel for pixel, through the same blit.
  const int bar_w = opts_.crt ? 0 : (int)vp.TopLeftX;
  osd::set_window(bar_w, client_h_, scale_);
  g_picture_aspect.store(output_aspect(), std::memory_order_relaxed);
  g_drawn_scale.store(scale_, std::memory_order_relaxed);
  if (c.ping_bar)
    for (const osd::LinePicture& p : osd::bar_lines(bar_w, client_h_)) {
      TextureEntry* e = get_texture(osd::texture_of<TextureRef>(p));
      if (!e) continue;
      D3D12_VIEWPORT at{(float)p.x, (float)p.y, (float)p.w, (float)p.h, 0, 1};
      list_->RSSetViewports(1, &at);
      const float whole[16] = {1, 1, 0, 0, 1.0f / p.w, 1.0f / p.h, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0};
      blit(srv_for(e->resource.Get(), false), whole);
    }
  D3D12_RESOURCE_BARRIER after[2] = {
    transition(out, D3D12_RESOURCE_STATE_RENDER_TARGET, out_rest),
    transition(efb_color_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)};
  list_->ResourceBarrier(2, after);
  beam_into_ = beam_into;
  bind_efb_targets();   // later commands in this frame render to the EFB again
}

// ---------------------------------------------------------------- the CRT beam simulator
// Its shader (beam_shader.h, vs_5_0 / ps_5_0), root signature (t0-t1 as a table, the 16 constants as
// root constants at b0), pipeline, descriptor heap and command lists; then the pictures (beam_resize).
void D3D12Backend::init_beam() {
  host::log("d3d12: building the CRT beam simulator");
  ComPtr<ID3DBlob> vs, ps, err;
  const D3D_SHADER_MACRO vertex[] = {{"VERTEX", "1"}, {nullptr, nullptr}};
  const size_t n = strlen(kBeamShader);
  if (FAILED(D3DCompile(kBeamShader, n, "beam", vertex, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vs, &err)) ||
      FAILED(D3DCompile(kBeamShader, n, "beam", nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, err.ReleaseAndGetAddressOf()))) {
    host::log("d3d12: the CRT beam simulator's shader did not compile (%s); it is off",
              err ? (const char*)err->GetBufferPointer() : "no message");
    beam_on_ = false;
    return;
  }
  // A failure here turns the beam off, not the renderer.
  bool ok = true;
  auto need = [&](HRESULT hr, const char* what) {
    if (ok && FAILED(hr)) { host::log("d3d12: CRT beam simulator: %s failed (0x%08X); it is off", what, (unsigned)hr); ok = false; }
    return ok;
  };
  D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
  D3D12_ROOT_PARAMETER rp[2]{};
  rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rp[0].DescriptorTable.NumDescriptorRanges = 1;
  rp[0].DescriptorTable.pDescriptorRanges = &range; rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; rp[1].Constants.ShaderRegister = 0;
  rp[1].Constants.Num32BitValues = sizeof(BeamConstants) / 4; rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  D3D12_ROOT_SIGNATURE_DESC rsd{2, rp, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
  ComPtr<ID3DBlob> sig;
  if (!need(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, err.ReleaseAndGetAddressOf()), "root signature") ||
      !need(device_->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&beam_root_)), "root signature object")) {
    beam_on_ = false; return;
  }
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
  pd.pRootSignature = beam_root_.Get();
  pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()}; pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
  pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  pd.SampleMask = UINT_MAX;
  pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
  pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;   // the back buffers' format
  need(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&beam_pso_)), "pipeline");
  D3D12_DESCRIPTOR_HEAP_DESC hd{};
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = kBeamPictures * kBeamPictures * 2; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (ok) need(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&beam_heap_)), "descriptor heap");
  for (auto& a : beam_alloc_) if (ok) need(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)), "allocator");
  if (ok) need(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&beam_done_)), "fence");
  if (ok) need(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, beam_alloc_[0].Get(), nullptr, IID_PPV_ARGS(&beam_list_)), "command list");
  if (!ok) { beam_pso_.Reset(); beam_on_ = false; return; }
  beam_list_->Close();
  beam_resize();
  beam_presenter_.start("d3d12", hwnd_, [this](const BeamPresenter::Pick& pick) { return beam_show(pick); },
                        [this](int i) { return fence_->GetCompletedValue() >= beam_ready_[i]; });
}

// The pictures at the window's size, their views, and N for the display the window is on. Called
// with the GPU idle (init, or create_swapchain_targets after its wait).
void D3D12Backend::beam_resize() {
  for (auto& img : beam_img_) img.Reset();
  beam_into_ = -1;
  beam_presenter_.configure(0, 0, false, true);
  if (client_w_ <= 0 || client_h_ <= 0) { beam_n_ = 0; return; }   // minimized: again at the next resize
  for (int i = 0; i < kBeamPictures; ++i) {
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = (UINT64)client_w_; rd.Height = (UINT)client_h_;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE black{}; black.Format = DXGI_FORMAT_R8G8B8A8_UNORM; black.Color[3] = 1.0f;
    const HRESULT hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &black,
                                                        IID_PPV_ARGS(&beam_img_[i]));
    if (FAILED(hr)) {
      host::log("d3d12: CRT beam simulator: no memory for its %dx%d pictures (0x%08X); off until the next resize", client_w_, client_h_, (unsigned)hr);
      for (auto& img : beam_img_) img.Reset();
      beam_n_ = 0;
      beam_release(beam_pacer_);
      return;
    }
    device_->CreateRenderTargetView(beam_img_[i].Get(), nullptr, rtv(RTV_BEAM + (UINT)i));
  }
  const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  for (int cur = 0; cur < kBeamPictures; ++cur)
    for (int prev = 0; prev < kBeamPictures; ++prev)
      for (int k = 0; k < 2; ++k) {
        D3D12_CPU_DESCRIPTOR_HANDLE h = beam_heap_->GetCPUDescriptorHandleForHeapStart();
        h.ptr += (SIZE_T)(((cur * kBeamPictures + prev) * 2 + k) * step);
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = DXGI_FORMAT_R8G8B8A8_UNORM; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(beam_img_[k ? prev : cur].Get(), &v, h);
      }
  beam_n_ = beam_setup(beam_pacer_, "d3d12", beam_n_, &beam_logged_, opts_);
  // The beam: two refreshes in line, so that one drawn late is not one lost. Without it, one frame.
  ComPtr<IDXGISwapChain2> sc2;
  if (frame_latency_waitable_ && SUCCEEDED(swapchain_.As(&sc2))) sc2->SetMaximumFrameLatency(beam_n_ ? 2 : 1);
  if (beam_n_) beam_presenter_.configure(beam_n_, host::window_refresh_rate(), opts_.beam_lcd, opts_.beam_timing == 0);
}

// One refresh's beam pass into the back buffer, submitted (not presented). Returns its slot: the caller marks
// beam_fence_ of it after the present. On beam_presenter_'s thread.
int D3D12Backend::beam_pass(int cur, int prev, const BeamConstants& k) {
  const int s = beam_slot_;
  beam_slot_ = (beam_slot_ + 1) % kBeamSlots;
  if (beam_done_->GetCompletedValue() < beam_fence_[s]) beam_done_->SetEventOnCompletion(beam_fence_[s], nullptr);   // this allocator's refresh (kBeamSlots ago) is finished
  const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  D3D12_GPU_DESCRIPTOR_HANDLE views = beam_heap_->GetGPUDescriptorHandleForHeapStart();
  views.ptr += (UINT64)((cur * kBeamPictures + prev) * 2) * step;
  check(beam_alloc_[s]->Reset(), "beam allocator reset");
  check(beam_list_->Reset(beam_alloc_[s].Get(), beam_pso_.Get()), "beam list reset");
  const UINT bb = swapchain_->GetCurrentBackBufferIndex();
  D3D12_RESOURCE_BARRIER to_target = transition(backbuffers_[bb].Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
  beam_list_->ResourceBarrier(1, &to_target);
  D3D12_CPU_DESCRIPTOR_HANDLE target = rtv(bb);
  beam_list_->OMSetRenderTargets(1, &target, FALSE, nullptr);
  D3D12_VIEWPORT vp{0, 0, (float)client_w_, (float)client_h_, 0, 1};
  D3D12_RECT sc{0, 0, client_w_, client_h_};
  beam_list_->RSSetViewports(1, &vp);
  beam_list_->RSSetScissorRects(1, &sc);
  beam_list_->SetGraphicsRootSignature(beam_root_.Get());
  ID3D12DescriptorHeap* heaps[] = {beam_heap_.Get()};
  beam_list_->SetDescriptorHeaps(1, heaps);
  beam_list_->SetGraphicsRootDescriptorTable(0, views);
  beam_list_->SetGraphicsRoot32BitConstants(1, sizeof k / 4, &k, 0);
  beam_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  beam_list_->DrawInstanced(3, 1, 0, 0);
  D3D12_RESOURCE_BARRIER to_present = transition(backbuffers_[bb].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
  beam_list_->ResourceBarrier(1, &to_present);
  check(beam_list_->Close(), "beam list close");
  ID3D12CommandList* lists[] = {beam_list_.Get()};
  present_queue_->ExecuteCommandLists(1, lists);
  return s;
}

// One refresh of the scan: the beam pass into the back buffer and Present(1, 0), once there is room (beam_presenter.h).
// While hidden, only test whether the window can be seen.
bool D3D12Backend::beam_show(const BeamPresenter::Pick& pick) {
  if (occluded_) {
    if (swapchain_->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) return false;
    occluded_ = false;
    host::log("d3d12: window visible, presents resumed");
  }
  if (frame_latency_waitable_) WaitForSingleObjectEx(frame_latency_waitable_, 50, FALSE);   // room in the display's line; without one, Present waits
  const BeamShow s = pick();
  const int slot = beam_pass(s.cur, s.prev, beam_constants(pic_rect_, s.n, s.prev_n, s.k, opts_.beam_gain_pct, opts_.beam_gamma, opts_.beam_scan, opts_.beam_pos_pct));
  const HRESULT r = swapchain_->Present(1, 0);
  ++beam_done_value_;
  present_queue_->Signal(beam_done_.Get(), beam_done_value_);
  beam_fence_[slot] = beam_done_value_;
  if (r == DXGI_ERROR_DEVICE_REMOVED || r == DXGI_ERROR_DEVICE_RESET)
    host::die("D3D12: the device was lost (%08X, reason %08X)", (unsigned)r, (unsigned)device_->GetDeviceRemovedReason());
  if (r != DXGI_STATUS_OCCLUDED) return true;
  occluded_ = true;
  host::log("d3d12: window hidden, presents paused");
  return false;
}

// Once a second at most: keeps the game texture cache inside texture_budget_bytes_ by dropping the
// textures drawn longest ago first, never one this frame has used (as Direct3D 11). A dropped
// texture waits in this slot's garbage until the GPU is done with it.
void D3D12Backend::trim_textures() {
  const double now = Stopwatch::now();
  if (now - texture_trim_time_ < 1.0) return;
  texture_trim_time_ = now;
  constexpr uint64_t kCopyIdleFrames = 3600;
  constexpr size_t kCopiesKept = 16;
  if (efb_copies_.size() > kCopiesKept) {
    uint32_t copies = 0;
    for (auto it = efb_copies_.begin(); it != efb_copies_.end();) {
      if (it->second.last_used + kCopyIdleFrames >= frame_counter_) { ++it; continue; }
      if (it->second.resource) frame_garbage_[slot_].push_back(it->second.resource);
      it = efb_copies_.erase(it); ++copies;
    }
    if (copies) {
      texture_sets_.clear();
      host::log("d3d12: %u idle EFB copy textures freed, %zu kept", copies, efb_copies_.size());
    }
  }
  uint64_t cached = 0;
  for (const auto& entry : textures_) cached += texture_bytes(entry.second.width, entry.second.height, entry.second.levels);
  if (cached <= texture_budget_bytes_) return;
  std::vector<std::pair<uint64_t, uint64_t>> order;   // (last_used, key)
  order.reserve(textures_.size());
  for (const auto& entry : textures_)
    if (entry.second.last_used != frame_counter_) order.emplace_back(entry.second.last_used, entry.first);
  std::sort(order.begin(), order.end());
  const uint64_t target = texture_budget_bytes_ - texture_budget_bytes_ / 10;
  uint64_t freed = 0;
  uint32_t dropped = 0;
  for (const auto& candidate : order) {
    if (cached - freed <= target) break;
    auto it = textures_.find(candidate.second);
    if (it == textures_.end()) continue;
    freed += texture_bytes(it->second.width, it->second.height, it->second.levels);
    if (it->second.resource) frame_garbage_[slot_].push_back(it->second.resource);
    textures_.erase(it);
    ++dropped;
  }
  if (!dropped) return;
  texture_sets_.clear();   // the descriptor sets name textures by pointer, and a new texture may reuse one
  host::log("d3d12: texture cache %.0f of %.0f MB budget; %u textures freed (%.0f MB), %zu kept",
            cached / 1048576.0, texture_budget_bytes_ / 1048576.0, dropped, freed / 1048576.0, textures_.size());
}

// The timestamps of the frame this slot held last, now that its fence has passed.
void D3D12Backend::read_gpu_timer() {
  if (!timer_pending_[slot_] || !timer_rb_[slot_]) return;
  timer_pending_[slot_] = false;
  const D3D12_RANGE range{0, 2 * sizeof(uint64_t)};
  uint64_t* ts = nullptr;
  if (FAILED(timer_rb_[slot_]->Map(0, &range, (void**)&ts)) || !ts) return;
  if (ts[1] > ts[0]) { const double took = (double)(ts[1] - ts[0]) * 1000.0 / (double)timer_freq_; gpu_frame_ms_sum_ += took; ++gpu_frame_ms_samples_; gpu_frame_took(took); }
  const D3D12_RANGE none{0, 0};
  timer_rb_[slot_]->Unmap(0, &none);
}

// ---------------------------------------------------------------- frame
void D3D12Backend::submit_frame(const Frame& frame) {
  if (PresentPacer* pacer = present_pacer()) pacer->frame_submitted();
  reflex_frame_id_ = gx::reflex_frame();   // the game frame this picture ends (gx::sync keeps them in step)
  reflex_marker(nvapi::SimulationEnd, reflex_frame_id_);
  reflex_marker(nvapi::RenderSubmitStart, reflex_frame_id_);
  set_presented_test_fill(frame.test_fill);
  integrate_compiled_pipelines();
  // Changes that remake targets run here, between frames: the command list is closed.
  if (opts_.anisotropy != anisotropy_applied_) { anisotropy_applied_ = opts_.anisotropy; sampler_sets_.clear(); }
  if (opts_.ssaa != ssaa_applied_ || pick_scale() != scale_ || opts_.msaa != msaa_applied_) {
    ssaa_applied_ = opts_.ssaa;
    if (pick_scale() != scale_ || opts_.msaa != msaa_applied_) {
      host::log("d3d12: dropping %zu EFB copy textures, internal scale %d -> %d", efb_copies_.size(), scale_, pick_scale());
      drop_efb_copies(); create_efb();
      host::log("d3d12: internal resolution now EFB x%d", scale_);
    }
  }
  struct FloatEnvironment {
    unsigned saved = _mm_getcsr();
    FloatEnvironment() { _mm_setcsr(0x1f80); }
    ~FloatEnvironment() { _mm_setcsr(saved); }
  } float_environment;
  // A window takes the picture's shape (no bars); fullscreen, CRT mode and Stretch keep theirs.
  host::window_set_aspect(opts_.crt || opts_.fullscreen || opts_.exclusive_fullscreen || opts_.aspect == AspectMode::Stretch
                              ? 0.0f : output_aspect());
  // Back from Alt+Tab: Windows left exclusive fullscreen; it is entered again (a no-op when it is on).
  if (host::window_take_activation() && opts_.exclusive_fullscreen) apply_fullscreen_mode();
  // Alt+Enter: from either fullscreen to a window (both off: exclusive alone left a borderless one
  // when fullscreen was set too); from a window back to the fullscreen it came from.
  if (host::window_take_fullscreen_toggle()) {
    if (opts_.exclusive_fullscreen || opts_.fullscreen || host::window_is_fullscreen()) {
      toggle_exclusive_ = opts_.exclusive_fullscreen;
      opts_.exclusive_fullscreen = false; opts_.fullscreen = false;
    } else if (toggle_exclusive_) opts_.exclusive_fullscreen = true;
    else opts_.fullscreen = true;
    apply_fullscreen_mode();
    if (pick_scale() != scale_) {
      host::log("d3d12: dropping %zu EFB copy textures, internal scale %d -> %d", efb_copies_.size(), scale_, pick_scale());
      drop_efb_copies(); create_efb();
    }
  }
  shader_wait_budget_us_ = 12000;
  capturing_efb_ = std::any_of(frame.copies.begin(), frame.copies.end(), [](const EfbCopy& c) { return !c.to_xfb; });
  ++frame_counter_;
  if (uber_draws_) {   // the last frame's draws the ubershaders drew while their own shaders compiled
    if (uber_logged_ < 20 && ++uber_logged_)
      host::log("d3d12: %llu draws used the ubershaders while their own shaders compiled%s", (unsigned long long)uber_draws_,
                uber_logged_ == 20 ? " (no more of these lines this session)" : "");
    uber_draws_ = 0;
  }
  // Submitted frames the GPU has not finished, before this frame waits for its slot.
  const uint64_t completed = fence_->GetCompletedValue();
  const unsigned frames_queued = fence_value_ > completed ? (unsigned)(fence_value_ - completed) : 0u;
  slot_ = (int)(frame_counter_ % FRAME_SLOTS);
  wait_fence(slot_fence_[slot_]);   // this slot's previous frame (FRAME_SLOTS frames ago) is finished
  read_gpu_timer();
  if (frame_counter_ % 300 == 0) {
    host::log("gpu: %.2f ms/frame, %u frames queued, textures %zu",
              gpu_frame_ms_samples_ ? gpu_frame_ms_sum_ / gpu_frame_ms_samples_ : 0.0, frames_queued, textures_.size());
    gpu_frame_ms_sum_ = 0; gpu_frame_ms_samples_ = 0;
  }
  vertex_ring_.reset(slot_); index_ring_.reset(slot_); constant_ring_.reset(slot_); upload_ring_.reset(slot_);
  frame_garbage_[slot_].clear();
  descriptor_garbage_[slot_].clear();
  trim_textures();

  // ---- plan the frame: indices and both constant blocks in one sweep over the draw list (each
  // DrawCall is ~5 KB, so a second sweep would miss cache on all of it), written into this slot's rings.
  Stopwatch sw;
  plans_.assign(frame.draws.size(), DrawPlan{});
  index_scratch_.clear();
  for (const FrameCommand& cmd : frame.commands) {
    if (cmd.kind != FrameCommand::Draw || cmd.index >= frame.draws.size()) continue;
    const DrawCall& dc = frame.draws[cmd.index];
    DrawPlan& plan = plans_[cmd.index];
    const uint32_t first = (uint32_t)index_scratch_.size();
    auto& idx = index_scratch_;
    auto append_indices = [&](uint32_t primitive, uint32_t count, uint32_t base) {
      if (append_segment_indices(idx, primitive, count, base) == DrawTopology::Lines) {
        plan.topo_type = TOPO_LINE;
        plan.topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST;
      }
    };
    if (dc.segment_count && dc.first_segment <= frame.segments.size() &&
        dc.segment_count <= frame.segments.size() - dc.first_segment) {
      for (uint32_t s = 0; s < dc.segment_count; ++s) {
        const DrawSegment& segment = frame.segments[dc.first_segment + s];
        append_indices(segment.primitive, segment.vertex_count, segment.first_vertex - dc.first_vertex);
      }
    } else {
      append_indices(dc.primitive, dc.vertex_count, 0);
    }
    if (index_scratch_.size() == first) continue;
    uint8_t *vs_cpu, *ps_cpu;
    if (!constant_ring_.alloc(VS_CONSTANT_STRIDE, 256, &vs_cpu, &plan.vs_constants) ||
        !constant_ring_.alloc(PS_CONSTANT_STRIDE, 256, &ps_cpu, &plan.ps_constants)) {
      index_scratch_.resize(first);
      continue;
    }
    plan.first_index = first;
    plan.index_count = (uint32_t)(index_scratch_.size() - first);
    plan.base_vertex = dc.first_vertex;
    plan.valid = true;
    {
      // Only the head of VSBlock is written (as Direct3D 11): the rest is read only by shader
      // variants this renderer never generates.
      VSConstants vs_constants;
      fill_vs_constants(dc, vs_constants, scale_);
      std::memcpy(vs_cpu, &vs_constants, vs_constants_bytes(dc));
      PSConstants ps_constants;
      fill_ps_constants(dc, ps_constants, scale_);
      std::memcpy(ps_cpu, &ps_constants, sizeof(PSConstants));
    }
  }
  g_prof[0] += sw.lap();   // index generation, planning and constants

  const size_t vertex_bytes = frame.vertices.size() * sizeof(Vertex);
  const size_t index_bytes = index_scratch_.size() * 4;
  frame_vbv_ = D3D12_VERTEX_BUFFER_VIEW{};
  frame_ibv_ = D3D12_INDEX_BUFFER_VIEW{};
  if (vertex_bytes) {
    uint8_t* cpu; D3D12_GPU_VIRTUAL_ADDRESS gpu;
    if (!vertex_ring_.alloc(vertex_bytes, 256, &cpu, &gpu)) { host::log("d3d12: vertex buffer allocation failed (%zu bytes)", vertex_bytes); for (auto& p : plans_) p.valid = false; }
    else { std::memcpy(cpu, frame.vertices.data(), vertex_bytes); frame_vbv_ = {gpu, (UINT)vertex_bytes, (UINT)sizeof(Vertex)}; }
  }
  if (index_bytes) {
    uint8_t* cpu; D3D12_GPU_VIRTUAL_ADDRESS gpu;
    if (!index_ring_.alloc(index_bytes, 256, &cpu, &gpu)) { host::log("d3d12: index buffer allocation failed"); for (auto& p : plans_) p.valid = false; }
    else { std::memcpy(cpu, index_scratch_.data(), index_bytes); frame_ibv_ = {gpu, (UINT)index_bytes, DXGI_FORMAT_R32_UINT}; }
  }
  g_prof[1] += sw.lap();   // vertex/index upload

  // ---- record the frame
  check(allocators_[slot_]->Reset(), "allocator reset");
  check(list_->Reset(allocators_[slot_].Get(), nullptr), "list reset");
  ID3D12DescriptorHeap* heaps[] = {srv_heap_.Get(), sampler_heap_.Get()};
  list_->SetDescriptorHeaps(2, heaps);
  if (timer_heap_) list_->EndQuery(timer_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, (UINT)slot_ * 2);
  if (efb_needs_clear_) {
    efb_needs_clear_ = false;
    const float black[4] = {0, 0, 0, 0};
    list_->ClearRenderTargetView(rtv(msaa_on() ? RTV_MSAA : RTV_EFB), black, 0, nullptr);
    list_->ClearDepthStencilView(dsv(msaa_on() ? DSV_MSAA : DSV_EFB), D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
    if (msaa_on()) {
      list_->ClearRenderTargetView(rtv(RTV_EFB), black, 0, nullptr);
      list_->ClearDepthStencilView(dsv(DSV_EFB), D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
    }
  }
  bind_efb_targets();
  if (frame_vbv_.SizeInBytes) list_->IASetVertexBuffers(0, 1, &frame_vbv_);
  if (frame_ibv_.SizeInBytes) list_->IASetIndexBuffer(&frame_ibv_);

  bool presented = false;
  for (const FrameCommand& cmd : frame.commands) {
    if (cmd.kind == FrameCommand::Draw) {
      if (cmd.index < frame.draws.size() && plans_[cmd.index].valid) execute_draw(frame.draws[cmd.index], plans_[cmd.index]);
    } else {
      const EfbCopy& c = frame.copies[cmd.index];
      // The EFB holds the finished image at the copy to the display buffer, which is the moment the
      // frame is what the player will see and before anything clears it for the next one.
      if (c.to_xfb) { present_efb(c); presented = true; }
      else execute_copy(c);
      if (c.clear) clear_efb(c);
    }
  }
  if (timer_heap_) {
    list_->EndQuery(timer_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, (UINT)slot_ * 2 + 1);
    list_->ResolveQueryData(timer_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, (UINT)slot_ * 2, 2, timer_rb_[slot_].Get(), 0);
    timer_pending_[slot_] = true;
  }
  check(list_->Close(), "list close");
  ID3D12CommandList* lists[] = {list_.Get()};
  queue_->ExecuteCommandLists(1, lists);

  if (presented && !beam_n_) {
    if (present_queue_ != queue_) {   // the swap chain is on the beam's queue: its present after this frame's work
      ++fence_value_;
      queue_->Signal(fence_.Get(), fence_value_);
      present_queue_->Wait(fence_.Get(), fence_value_);
    }
    // At most one frame in line for the display (the waitable swap chain); not while hidden, when no
    // present is made to signal it.
    if (!occluded_) wait_frame_latency();
    const bool synced = opts_.vsync;
    PresentPacer* pacer = present_pacer();
    // Tapped (Groovy MiSTer output): paced even while the window is hidden, as the picture goes out anyway.
    if (pacer && (!occluded_ || tapped_)) {
      // CRT mode: finish the frame on the GPU, let frame delay hold it until the beam is in the
      // hidden window (or not, when it is late), then flip at once.
      ++fence_value_;
      queue_->Signal(fence_.Get(), fence_value_);
      pacer->gpu_submitted();
      while (fence_->GetCompletedValue() < fence_value_) YieldProcessor();
      if (tapped_ && tap_readback_) {
        const D3D12_RANGE range{0, (SIZE_T)tap_pitch_ * tap_h_};
        void* data = nullptr;
        if (SUCCEEDED(tap_readback_->Map(0, &range, &data)) && data) {
          pacer->frame_pixels((const uint8_t*)data, (int)tap_w_, (int)tap_h_, tap_pitch_);
          const D3D12_RANGE none{0, 0};
          tap_readback_->Unmap(0, &none);
        }
      }
      pacer->frame_ready();
    }
    reflex_marker(nvapi::RenderSubmitEnd, reflex_frame_id_);
    reflex_marker(nvapi::PresentStart, reflex_frame_id_);
    // While hidden, only test whether the window can be seen again.
    flip_stats_.before_present();
    if (!occluded_) host::input_timing::present_begin(host::now_seconds());
    const HRESULT present_result = [&] { host::perf::Scope wait_cost(host::perf::Stage::Wait);
        const bool immediate = !synced || pacer;
        return occluded_ ? swapchain_->Present(0, DXGI_PRESENT_TEST)
            : swapchain_->Present(immediate ? 0 : 1, (immediate && allow_tearing_ && !fullscreen_state_.exclusive_active) ? DXGI_PRESENT_ALLOW_TEARING : 0); }();
    if (!occluded_) host::input_timing::present_end(host::now_seconds());
    reflex_marker(nvapi::PresentEnd, reflex_frame_id_);
    if (!occluded_) flip_stats_.after_present(swapchain_.Get(), pacer);
    if (pacer) pacer->presented();
    if (present_result == DXGI_ERROR_DEVICE_REMOVED || present_result == DXGI_ERROR_DEVICE_RESET)
      host::die("D3D12: the device was lost (%08X, reason %08X)", (unsigned)present_result, (unsigned)device_->GetDeviceRemovedReason());
    if ((present_result == DXGI_STATUS_OCCLUDED) != occluded_) {
      occluded_ = present_result == DXGI_STATUS_OCCLUDED;
      host::log(occluded_ ? "d3d12: window hidden, presents paused" : "d3d12: window visible, presents resumed");
    }
    ++frames_presented_;
  }
  // Signal, do not wait: the next frame records while the GPU finishes this one.
  ++fence_value_;
  queue_->Signal(fence_.Get(), fence_value_);
  slot_fence_[slot_] = fence_value_;
  // The beam simulator: its thread shows the picture once the GPU has finished it. Nothing is waited for here.
  if (beam_into_ >= 0) {
    beam_ready_[beam_into_] = fence_value_;
    beam_presenter_.publish(beam_into_);
    beam_into_ = -1;
    ++frames_presented_;
  }
}

// ---------------------------------------------------------------- pipeline prewarm
static bool read_recipe_file(const std::string& path, std::vector<PipelineRecipe>& out) {
  std::ifstream file(path, std::ios::binary);
  uint64_t header[3]{};
  if (!file.read((char*)header, sizeof(header)) || header[0] != 0x3150535247505847ull || header[1] > 16384) return false;
  std::vector<PipelineRecipe> recipes((size_t)header[1]);
  if (!file.read((char*)recipes.data(), recipes.size() * sizeof(PipelineRecipe)) ||
      hash_bytes(recipes.data(), recipes.size() * sizeof(PipelineRecipe)) != header[2]) return false;
  out.insert(out.end(), recipes.begin(), recipes.end());
  return true;
}

void D3D12Backend::prewarm_pipelines() {
  wait_for_ubershaders();
  std::vector<PipelineRecipe> recipes;
  read_recipe_file(shader_cache_root_ + "/recipes.bin", recipes);
  std::error_code ec;
  for (auto& entry : std::filesystem::directory_iterator(shader_cache_root_, ec))
    if (entry.is_directory(ec)) read_recipe_file(entry.path().string() + "/recipes.bin", recipes);
  if (recipes.empty()) return;
  std::unordered_set<std::string> seen;
  std::unordered_set<PipeKey, PipeKeyHash> keys_seen;
  Stopwatch timer;
  size_t queued = 0;
  for (const auto& recipe : recipes) {
    if ((recipe.topology != TOPO_TRIANGLE && recipe.topology != TOPO_LINE) ||
        (recipe.xf[0x3F] & 15) > 8 || (recipe.xf[9] & 3) > 2) continue;
    if (!seen.insert(std::string((const char*)&recipe, sizeof recipe)).second) continue;
    if (pipeline_recipes_.size() >= 16384) break;
    DrawCall draw{}; draw.components = recipe.components; draw.bp = recipe.bp;
    std::memcpy(draw.xf_regs, recipe.xf, sizeof(recipe.xf));
    VSUid vsu = make_vs_uid(draw); PSUid psu = make_ps_uid(draw);
    PipeKey key{vsu.hash(), psu.hash(), draw.bp.blendmode() & 0xFFFF, draw.bp.zmode() & 0x1F, draw.bp.cullmode(), recipe.topology,
                draw.bp.zcontrol() & 7, msaa_samples_};
    if (pipelines_.count(key)) { if (keys_seen.insert(key).second) pipeline_recipes_.push_back(recipe); continue; }
    // Ubershaders mode: only the z-texture draws' own shaders (the recipe is kept for the other modes).
    if (uber_only() && !(draw.bp.ztex2() & 12)) {
      if (keys_seen.insert(key).second) pipeline_recipes_.push_back(recipe);
      uber_states_.insert(PipeKey{kUberVS, kUberPS, key.blend, key.zmode, key.cull, key.topology, key.pixel_format, key.samples});
      continue;
    }
    if (!pipelines_pending_.insert(key).second) continue;
    keys_seen.insert(key);
    { std::lock_guard<std::mutex> lk(shader_mutex_); shader_jobs_.push_back(ShaderJob{key, vsu, psu, recipe}); }
    ++queued;
  }
  if (uber_only() && uber_ready()) {   // Ubershaders mode: their PSO for every known state, before the first frame
    uber_queued_known_ = true;
    for (const PipeKey& k : uber_states_) {
      if (pipelines_.count(k) || !pipelines_pending_.insert(k).second) continue;
      ShaderJob job{}; job.key = k; job.uber = true;
      { std::lock_guard<std::mutex> lk(shader_mutex_); shader_jobs_.push_back(std::move(job)); }
      ++queued;
    }
  }
  shader_cv_.notify_all();
  const size_t total = pipelines_.size() + queued;
  // A cache that is already warm finishes in a moment; the progress panel only appears once the
  // wait is long enough to notice, so a normal launch never flashes it.
  const double panel_after = host::now_seconds() + 0.4;
  for (;;) {
    integrate_compiled_pipelines();
    size_t pending = pipelines_pending_.size();
    wchar_t title[192]; swprintf(title, 192, L"%ls  |  compiling shaders %zu / %zu", host::window_title_base().c_str(), total - pending, total);
    host::window_set_title(title);
    if (pending && host::now_seconds() >= panel_after)
      host::loading_show(L"Compiling shaders (first launch of this version)", total - pending, total);
    if (!pending) break;
    { host::perf::Scope wait_cost(host::perf::Stage::Wait);
      std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
  }
  host::loading_close();
  host::window_set_title(host::window_title_base().c_str());
  host::log("d3d12: prewarmed %zu pipelines from %zu recipes before guest startup in %.1f ms", pipelines_.size(), pipeline_recipes_.size(), timer.lap() * 1000.0);
}

void D3D12Backend::save_pipeline_recipes() {
  if (pipeline_recipes_.empty()) return;
  std::unordered_set<std::string> seen;
  std::vector<PipelineRecipe> unique;
  for (const auto& r : pipeline_recipes_) if (seen.insert(std::string((const char*)&r, sizeof r)).second) unique.push_back(r);
  uint64_t header[3] = {0x3150535247505847ull, unique.size(), hash_bytes(unique.data(), unique.size() * sizeof(PipelineRecipe))};
  std::vector<uint8_t> data(sizeof(header) + unique.size() * sizeof(PipelineRecipe));
  std::memcpy(data.data(), header, sizeof(header));
  std::memcpy(data.data() + sizeof(header), unique.data(), data.size() - sizeof(header));
  write_cache_file(shader_cache_root_ + "/recipes.bin", data.data(), data.size());
}

}  // namespace

std::string d3d12_profile_line() {
  char buf[512];
  double n = (double)std::max<uint64_t>(1, g_prof_draws);
  double l = (double)std::max<uint64_t>(1, g_pipe_lookups);
  snprintf(buf, sizeof buf, "%llu draws: plan+constants %.2f, upload %.2f, pipeline %.2f, bind %.2f, draw %.2f us/draw | pipeline cache hits %llu, lookups %llu (uid %.2f + map %.2f us), created %llu, draws on the fallback pipeline while compiling %llu | EFB-copy textures: found %llu, MISSED %llu",
           (unsigned long long)g_prof_draws, 1e6 * g_prof[0] / n, 1e6 * g_prof[1] / n, 1e6 * g_prof[3] / n, 1e6 * g_prof[4] / n, 1e6 * g_prof[5] / n,
           (unsigned long long)g_pipe_hits, (unsigned long long)g_pipe_lookups, 1e6 * g_prof[6] / l, 1e6 * g_prof[7] / l, (unsigned long long)g_pipe_creates, (unsigned long long)g_pipe_skips,
           (unsigned long long)g_efb_tex_hit, (unsigned long long)g_efb_tex_miss);
  std::memset(g_prof, 0, sizeof g_prof); g_prof_draws = g_pipe_hits = g_pipe_lookups = g_pipe_creates = g_pipe_skips = 0;
  g_efb_tex_hit = g_efb_tex_miss = 0;
  return buf;
}

// Asked before the renderer is made, with plain DXGI and D3D12 and without making a device (Melee
// Unlocked's d3d12_usable, without its crash guards: Direct3D 11 is asked the same way).
bool d3d12_usable() {
  static const bool usable = [] {
    ComPtr<IDXGIFactory4> factory;
    const HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) { host::log("d3d12: no DXGI factory (0x%08X)", (unsigned)hr); return false; }
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; enum_adapter_fastest_first(factory.Get(), i, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i) {
      DXGI_ADAPTER_DESC1 desc;
      if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
      const HRESULT device = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr);
      // An Intel GPU whose highest level is Direct3D 11 (HD 4600 and others of its age) runs Direct3D 12
      // through an old driver path that lost the device in a match on Melee Unlocked's reports.
      if (SUCCEEDED(device) && desc.VendorId == 0x8086 &&
          FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, __uuidof(ID3D12Device), nullptr))) {
        host::log("d3d12: this Intel GPU's highest level is Direct3D 11; Direct3D 12 is not offered");
        return false;
      }
      if (SUCCEEDED(device)) return true;
      host::log("d3d12: adapter %u cannot make a device (0x%08X)", i, (unsigned)device);
    }
    return false;
  }();
  return usable;
}

Backend* create_d3d12_backend(void* hwnd, int w, int h, const RenderOptions& options) {
  try {
    return new D3D12Backend((HWND)hwnd, w, h, options);
  } catch (const std::exception& e) {
    host::log("d3d12: backend unavailable (%s)", e.what());
    return nullptr;
  }
}
const RenderOptions& d3d12_options(Backend* backend) { return static_cast<D3D12Backend*>(backend)->options(); }
void d3d12_resize(Backend* backend, int w, int h) { static_cast<D3D12Backend*>(backend)->resize(w, h); }
void d3d12_stats(Backend* backend, uint32_t* frames, uint32_t* pipelines, uint32_t* textures) {
  auto* b = static_cast<D3D12Backend*>(backend);
  if (frames) *frames = b->frames_presented();
  if (pipelines) *pipelines = b->pipeline_count();
  if (textures) *textures = b->texture_count();
}

}  // namespace gx
