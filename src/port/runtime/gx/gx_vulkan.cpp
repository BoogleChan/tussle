// Vulkan renderer for the shared GX command decoder: one backend for Windows and Linux.
// The generated GX shaders (gx_shader.cpp, HLSL) stay the single TEV/lighting implementation:
// Windows compiles them to SPIR-V with the DirectX Shader Compiler the game already ships
// (dxcompiler.dll), Linux with glslangValidator as the OpenGL renderer does. The loader (vulkan-1 /
// libvulkan.so.1) is opened at run time, so a machine without Vulkan still starts on another backend.
// What it draws follows the Direct3D 12 renderer: the EFB at the internal scale, EFB copies into
// textures keyed by their address, and the shared present pass (present_shader.h: box filter,
// sharpening, colour, ambient occlusion, the CRT model) onto the window. Pacing follows it too: two
// frames in flight, the presentation loop's deadline, and the display's own vertical blanks for the
// G-Sync / FreeSync verdict (vrr_detect.h, vblank_clock.h); a present wait (VK_KHR_present_wait) is
// there for measurement, off by default. AMD FSR upscales on Vulkan too (gx_fsr_vk.cpp); NVIDIA
// DLSS, Reflex and XeSS stay Direct3D 12 features.
// SPDX-License-Identifier: GPL-2.0-or-later
#define VK_NO_PROTOTYPES
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <dxgi.h>
#include <dxcapi.h>
#include <wrl/client.h>
#include <vulkan/vulkan.h>
#include "gx_vulkan.h"
#include "gx_shader.h"
#include "gx_ubershader.h"
#include "gx_texture.h"
#include "gx_osd.h"
#include "present_shader.h"
#include "beam_shader.h"
#include "beam_pacer.h"
#include "beam_presenter.h"
#include "vulkan_recipes.h"
#include "gx_state_recipes.h"
#ifndef GX_VULKAN_CACHE_VERSION
#define GX_VULKAN_CACHE_VERSION "unversioned"   // a build without CMake's definition (src/port/CMakeLists.txt)
#endif
// The jitter sequence the Direct3D 12 upscalers use, and publish_latency for the render latency
// readout (Linux and macOS: port/linux/full/gpu_features_linux.cpp).
#include "host.h"
#include "input_timing.h"
#include "exi_slippi.h"
#include "window.h"
#include "sim_work.h"
#include "fullscreen_state.h"
#include "gx_backend.h"
#include "gx_core.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <chrono>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <thread>
#include <vector>

namespace gx {
namespace {

// ---- Loader -------------------------------------------------------------------------------------

#define MU_VK_GLOBAL(X) X(vkCreateInstance) X(vkEnumerateInstanceExtensionProperties) X(vkEnumerateInstanceVersion)
// Extension functions load as null when the extension is not enabled; every use checks first.
#define MU_VK_SURFACE_PLATFORM(X) X(vkCreateWin32SurfaceKHR) X(vkGetPhysicalDeviceSurfacePresentModes2EXT)
#define MU_VK_DEVICE_PLATFORM(X) X(vkAcquireFullScreenExclusiveModeEXT) X(vkReleaseFullScreenExclusiveModeEXT)
#define MU_VK_INSTANCE(X) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) \
  X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceFeatures) \
  X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) \
  X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
  X(vkGetPhysicalDeviceSurfacePresentModesKHR) X(vkEnumerateDeviceExtensionProperties) X(vkGetPhysicalDeviceFeatures2) \
  X(vkGetPhysicalDeviceMemoryProperties2) X(vkGetPhysicalDeviceProperties2) X(vkCreateDebugUtilsMessengerEXT) X(vkDestroyDebugUtilsMessengerEXT) MU_VK_SURFACE_PLATFORM(X)
#define MU_VK_DEVICE(X) X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) \
  X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) X(vkQueueSubmit) X(vkQueueWaitIdle) \
  X(vkDeviceWaitIdle) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkResetCommandPool) \
  X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) \
  X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
  X(vkAllocateMemory) X(vkFreeMemory) X(vkBindBufferMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkCreateImage) \
  X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) X(vkDestroyImageView) \
  X(vkCreateSampler) X(vkDestroySampler) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) \
  X(vkDestroyPipelineLayout) X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) \
  X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
  X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) X(vkCreatePipelineCache) X(vkDestroyPipelineCache) \
  X(vkGetPipelineCacheData) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdPipelineBarrier) X(vkCmdBindPipeline) \
  X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) X(vkCmdBindIndexBuffer) X(vkCmdSetViewport) X(vkCmdSetScissor) \
  X(vkCmdDrawIndexed) X(vkCmdDraw) X(vkCmdClearAttachments) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyImage) \
  X(vkCmdPushConstants) X(vkWaitForPresentKHR) X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdResetQueryPool) \
  X(vkCmdWriteTimestamp) X(vkGetQueryPoolResults) X(vkGetFenceStatus) X(vkCmdPushDescriptorSetKHR) \
  X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCmdBeginRenderPass) \
  X(vkCmdEndRenderPass) MU_VK_DEVICE_PLATFORM(X)

#define MU_VK_DECLARE(name) PFN_##name name = nullptr;
MU_VK_GLOBAL(MU_VK_DECLARE)
MU_VK_INSTANCE(MU_VK_DECLARE)
MU_VK_DEVICE(MU_VK_DECLARE)
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;

bool load_loader() {
  static const bool loaded = [] {
    HMODULE library = LoadLibraryW(L"vulkan-1.dll");
    if (!library) return false;
    vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)(void*)GetProcAddress(library, "vkGetInstanceProcAddr");
    if (!vkGetInstanceProcAddr) return false;
#define MU_VK_LOAD_GLOBAL(name) name = (PFN_##name)vkGetInstanceProcAddr(nullptr, #name);
    MU_VK_GLOBAL(MU_VK_LOAD_GLOBAL)
    return vkCreateInstance && vkEnumerateInstanceExtensionProperties;
  }();
  return loaded;
}
void load_instance(VkInstance instance) {
#define MU_VK_LOAD_INSTANCE(name) name = (PFN_##name)vkGetInstanceProcAddr(instance, #name);
  MU_VK_INSTANCE(MU_VK_LOAD_INSTANCE)
}
void load_device(VkDevice device) {
#define MU_VK_LOAD_DEVICE(name) name = (PFN_##name)vkGetDeviceProcAddr(device, #name);
  MU_VK_DEVICE(MU_VK_LOAD_DEVICE)
}

void check(VkResult r, const char* what) {
  if (r != VK_SUCCESS) throw std::runtime_error(std::string("vulkan: ") + what + " failed (" + std::to_string((int)r) + ")");
}

// ---- Shaders: HLSL to SPIR-V ----------------------------------------------------------------------

// Bindings shared by every GX program: b0 VSBlock and b1 PSBlock (dynamic uniform buffers), the
// eight textures as one array at 2 and the eight samplers at 3 (register shifts below).
constexpr uint32_t kBindingVS = 0, kBindingPS = 1, kBindingTex = 2, kBindingSamp = 3, kBindingUber = 4;   // kBindingUber: gx_ubershader.cpp

// The Vulkan namespace under the shader cache folder (--shader-cache, "shadercache" by default, as the
// Direct3D renderers use it). It was always "shadercache" beside the working folder, which the Mac app
// (it passes its own folder, outside the read-only bundle) and the tests could not move.
std::mutex g_cache_mutex;
std::filesystem::path g_cache_root = "shadercache";
// The SPIR-V the device takes, set at device creation before any shader is compiled:
//  13  Vulkan 1.3's, optimized (HLSL's discard as demote-to-helper): a 1.3 device rendering dynamically;
//  10  Vulkan 1.0's, not optimized: older drivers (the default there). CRT Emudriver's AMD driver
//      (Vulkan 1.1.70, 2018) crashed inside its shader compiler on the optimized Vulkan 1.1 SPIR-V of the
//      very first pipeline; plain 1.0 SPIR-V, close to what glslang gives Dolphin, is what such drivers
//      were tested with;
//  11  Vulkan 1.1's, optimized, and 12 Vulkan 1.0's, optimized: MELEE_VULKAN_SHADERS=vk11 or vk10, to compare.
// Each kind has its own cache folder (SPIR-V, recipes and the pipeline cache), so a PC with both kinds
// of GPU, as a CRT setup has, keeps both.
std::atomic<int> g_spirv_env{13};
std::filesystem::path shader_cache_dir() {
  std::lock_guard<std::mutex> lock(g_cache_mutex);   // the render thread and the pipeline worker both ask
  static std::filesystem::path made;
  const int env = g_spirv_env.load();
  const std::filesystem::path p = g_cache_root / (env >= 13 ? "vulkan-v1" : env == 11 ? "vulkan-v1-vk11" : env == 12 ? "vulkan-v1-vk10" : "vulkan-v1-compat");
  if (p != made) { std::error_code ec; std::filesystem::create_directories(p, ec); made = p; }
  return p;
}

std::vector<uint32_t> read_spirv(const std::filesystem::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return {};
  std::string bytes((std::istreambuf_iterator<char>(f)), {});
  if (bytes.size() < 20 || bytes.size() % 4) return {};
  std::vector<uint32_t> words(bytes.size() / 4);
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words[0] == 0x07230203u ? words : std::vector<uint32_t>{};
}

struct Dxc {
  Microsoft::WRL::ComPtr<IDxcUtils> utils;
  Microsoft::WRL::ComPtr<IDxcCompiler3> compiler;
};
Dxc* dxc() {
  static Dxc* instance = [] () -> Dxc* {
    HMODULE module = LoadLibraryW(L"dxcompiler.dll");
    if (!module) { host::log("vulkan: dxcompiler.dll is missing beside the game"); return nullptr; }
    auto create = (DxcCreateInstanceProc)(void*)GetProcAddress(module, "DxcCreateInstance");
    auto* d = new Dxc;
    if (!create || FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&d->utils))) || FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&d->compiler)))) {
      host::log("vulkan: the shader compiler did not start"); delete d; return nullptr;
    }
    return d;
  }();
  return instance;
}
// present: the shared present pass (present_shader.h): b0 at 0, t0..t3 at 1..4, s0 at 5, and the
// vertex shader's Direct3D clip space flipped for Vulkan.
std::vector<uint32_t> compile_hlsl(const std::string& hlsl, bool vertex, std::string* error, const char* entry = "main", bool present = false) {
  Dxc* d = dxc();
  if (!d) { *error = "no shader compiler"; return {}; }
  DxcBuffer source{hlsl.data(), hlsl.size(), DXC_CP_UTF8};
  const std::wstring wentry(entry, entry + std::strlen(entry));
  const int env = g_spirv_env.load();
  const wchar_t* target_env = env >= 13 ? L"-fspv-target-env=vulkan1.3" : env == 11 ? L"-fspv-target-env=vulkan1.1" : L"-fspv-target-env=vulkan1.0";
  const wchar_t* optimize = env == 10 ? L"-O0" : L"-O3";
  std::vector<const wchar_t*> args = {L"-spirv", L"-E", wentry.c_str(), L"-T", vertex ? L"vs_6_0" : L"ps_6_0", target_env,
                                      L"-fvk-b-shift", L"0", L"0", L"-fvk-t-shift", present ? L"1" : L"2", L"0",
                                      L"-fvk-s-shift", present ? L"5" : L"3", L"0", optimize, L"-Wno-ignored-attributes"};
  if (present && vertex) args.push_back(L"-fvk-invert-y");
  Microsoft::WRL::ComPtr<IDxcResult> result;
  if (FAILED(d->compiler->Compile(&source, args.data(), (UINT32)args.size(), nullptr, IID_PPV_ARGS(&result)))) { *error = "compile call failed"; return {}; }
  HRESULT status = E_FAIL; result->GetStatus(&status);
  if (FAILED(status)) {
    Microsoft::WRL::ComPtr<IDxcBlobUtf8> errors;
    result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
    *error = errors && errors->GetStringLength() ? std::string(errors->GetStringPointer(), errors->GetStringLength()) : "unknown error";
    return {};
  }
  Microsoft::WRL::ComPtr<IDxcBlob> object;
  result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
  if (!object || object->GetBufferSize() % 4) { *error = "no SPIR-V output"; return {}; }
  std::vector<uint32_t> words(object->GetBufferSize() / 4);
  std::memcpy(words.data(), object->GetBufferPointer(), object->GetBufferSize());
  return words;
}

// SPIR-V for one HLSL source, from the disk cache when it was compiled before.
uint64_t spirv_hash(const std::string& hlsl, bool vertex, const char* entry = "main", bool present = false) {
  uint64_t hash = hash_bytes(hlsl.data(), hlsl.size()) ^ (vertex ? 0x5653ull : 0x5053ull);
  return hash ^ (hash_bytes(entry, std::strlen(entry)) * 31 + (present ? 0x7071ull : 0));
}
std::filesystem::path spirv_path(uint64_t hash, bool vertex) {
  char name[40]; std::snprintf(name, sizeof name, "%s-%016llx.spv", vertex ? "vs" : "ps", (unsigned long long)hash);
  return shader_cache_dir() / name;
}
std::vector<uint32_t> spirv_for(const std::string& hlsl, bool vertex, const char* entry = "main", bool present = false) {
  const auto path = spirv_path(spirv_hash(hlsl, vertex, entry, present), vertex);
  std::vector<uint32_t> words = read_spirv(path);
  if (!words.empty()) return words;
  // One compile at a time: the render thread and the pipeline worker both come here, the shader
  // compiler is one instance (Windows) or works through files named after the process (Linux), and
  // two compiles of the same shader would write the same cache file.
  static std::mutex compile_mutex;
  std::lock_guard<std::mutex> lock(compile_mutex);
  words = read_spirv(path);
  if (!words.empty()) return words;
  std::string error;
  words = compile_hlsl(hlsl, vertex, &error, entry, present);
  if (words.empty()) throw std::runtime_error("vulkan: shader compile failed: " + error.substr(0, 600));
  std::ofstream f(path, std::ios::binary);
  f.write(reinterpret_cast<const char*>(words.data()), (std::streamsize)(words.size() * 4));
  return words;
}

// The fixed passes: an EFB region into a copy texture, and the frame onto the window.
const char* kBlitShader = R"(
[[vk::push_constant]] struct PC { float4 rect; float4 box; int4 kind; } pc;
[[vk::binding(0)]] Texture2D src;
[[vk::binding(1)]] SamplerState samp;
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
#ifdef VERTEX
V main(uint id : SV_VertexID) {
  float2 p = float2((id << 1) & 2, id & 2);
  V o; o.pos = float4(p * 2 - 1, 0, 1); o.uv = pc.rect.zw + p * pc.rect.xy; return o;
}
#else
float3 window(float2 uv) {
  int nx = pc.kind.y, ny = pc.kind.z;
  if (nx <= 1 && ny <= 1) return src.SampleLevel(samp, uv, 0).rgb;
  float2 foot = pc.box.xy;
  float3 acc = 0;
  for (int y = 0; y < ny; ++y)
    for (int x = 0; x < nx; ++x)
      acc += src.SampleLevel(samp, uv + (float2(x, y) + 0.5) / float2(nx, ny) * foot - 0.5 * foot, 0).rgb;
  return acc / (nx * ny);
}
float4 main(V i) : SV_Target {
  if (pc.kind.x == 3) {   // the window: the frame region averaged over each output pixel
    // box.z > 0: Deflicker (render_options.h): that far, one line of 480, to the lines above and below.
    if (pc.box.z > 0.0) return float4(window(i.uv) * 0.5 + (window(i.uv - float2(0, pc.box.z)) + window(i.uv + float2(0, pc.box.z))) * 0.25, 1);
    return float4(window(i.uv), 1);
  }
  float4 c = src.SampleLevel(samp, i.uv, 0);
  if (pc.kind.x == 1) c.a = 1;
  if (pc.kind.x == 2) {
    uint z = min(uint((1 - c.r) * 16777216.0), 0xFFFFFFu);
    c = float4(float3((z >> 16) & 255u, (z >> 8) & 255u, z & 255u) / 255.0, 1);
  }
  return c;
}
#endif
)";
struct BlitConstants { float rect[4]; float box[4]; int32_t kind[4]; };

// ---- Memory -------------------------------------------------------------------------------------

// Images share large blocks (Melee keeps thousands of textures alive, more than a driver's limit of
// separate allocations). A block is handed back when its last image is gone.
struct Allocation { VkDeviceMemory memory = VK_NULL_HANDLE; VkDeviceSize offset = 0; int block = -1; VkDeviceSize size = 0; };

class Heap {
 public:
  void init(VkDevice device, VkPhysicalDevice physical) {
    device_ = device; vkGetPhysicalDeviceMemoryProperties(physical, &props_);
  }
  uint32_t type(uint32_t bits, VkMemoryPropertyFlags want) const {
    for (uint32_t i = 0; i < props_.memoryTypeCount; ++i)
      if ((bits & (1u << i)) && (props_.memoryTypes[i].propertyFlags & want) == want) return i;
    throw std::runtime_error("vulkan: no suitable memory type");
  }
  Allocation allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags want) {
    const uint32_t t = type(req.memoryTypeBits, want);
    constexpr VkDeviceSize kBlock = 64ull << 20;
    if (req.size > kBlock / 2) {
      VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, t};
      Allocation a; check(vkAllocateMemory(device_, &info, nullptr, &a.memory), "dedicated allocation");
      a.size = req.size; held_ += req.size; return a;
    }
    for (size_t i = 0; i < blocks_.size(); ++i) {
      Block& b = blocks_[i];
      if (!b.memory || b.type != t) continue;
      const VkDeviceSize at = (b.used + req.alignment - 1) / req.alignment * req.alignment;
      if (at + req.size > kBlock) continue;
      b.used = at + req.size; ++b.live;
      return {b.memory, at, (int)i};
    }
    Block b; b.type = t;
    VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, kBlock, t};
    check(vkAllocateMemory(device_, &info, nullptr, &b.memory), "memory block");
    held_ += kBlock;
    b.used = req.size; b.live = 1;
    for (size_t i = 0; i < blocks_.size(); ++i) if (!blocks_[i].memory) { blocks_[i] = b; return {b.memory, 0, (int)i}; }
    blocks_.push_back(b);
    return {b.memory, 0, (int)blocks_.size() - 1};
  }
  void release(const Allocation& a) {
    if (a.block < 0) { if (a.memory) { vkFreeMemory(device_, a.memory, nullptr); held_ -= std::min(held_, a.size); } return; }
    Block& b = blocks_[a.block];
    if (--b.live == 0) { vkFreeMemory(device_, b.memory, nullptr); b = Block{}; held_ -= std::min<VkDeviceSize>(held_, 64ull << 20); }
  }
  void destroy() { for (auto& b : blocks_) if (b.memory) vkFreeMemory(device_, b.memory, nullptr); blocks_.clear(); }
  // Device memory this heap holds: whole blocks plus dedicated allocations.
  VkDeviceSize bytes() const { return held_; }
 private:
  struct Block { VkDeviceMemory memory = VK_NULL_HANDLE; VkDeviceSize used = 0; uint32_t type = 0; int live = 0; };
  VkDevice device_ = VK_NULL_HANDLE;
  VkPhysicalDeviceMemoryProperties props_{};
  std::vector<Block> blocks_;
  VkDeviceSize held_ = 0;
};

struct Image {
  VkImage image = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  Allocation memory;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
  uint32_t width = 0, height = 0, levels = 1;
  uint64_t used = 0, bytes = 0;
  uint64_t charged = 0;   // a pack replacement's share of the replacement budget, given back when it goes
  VkFramebuffer framebuffer = VK_NULL_HANDLE;   // render-pass path: an EFB copy target's (made on first use)
};

struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  uint8_t* mapped = nullptr;
  VkDeviceSize size = 0, used = 0;
};

// ---- Pipelines ----------------------------------------------------------------------------------

struct PipelineKey {
  uint64_t vs = 0, ps = 0;
  uint32_t state = 0;   // blend, depth, cull, topology, fill (see pipeline_state)
  bool operator==(const PipelineKey& o) const { return vs == o.vs && ps == o.ps && state == o.state; }
};
struct PipelineKeyHash { size_t operator()(const PipelineKey& k) const { return size_t(k.vs ^ (k.ps * 31) ^ (uint64_t(k.state) << 7)); } };

// Set while a Vulkan renderer runs: the settings panel then needs no probe instance.
bool g_vulkan_running = false;

// Frames in flight. Two, as the Direct3D 12 renderer (its FRAME_SLOTS): with three the CPU could run
// two whole GPU frames ahead, and when the GPU was the bottleneck those two frames sat in the queue
// as input delay for the whole session. The slot fence only ever waits when the GPU is already more
// than a frame behind. The swapchain keeps three images so acquiring one never waits on the display
// (the present wait below holds the queue instead, after the frame is recorded and submitted).
constexpr int kFrames = 2;
// Pipeline state bit: the draw also writes motion vectors and the HUD mask (attachments 1 and 2),
// for the upscaler. Bits 19 to 22 hold the sample count.
constexpr uint32_t kStateUpscaleOutputs = 1u << 26;
inline VkSampleCountFlagBits state_samples(uint32_t state) { return VkSampleCountFlagBits((state >> 19) & 0xF); }
constexpr VkDeviceSize kRingBytes = 96ull << 20;   // vertices, indices, constants and uploads of one frame

class VulkanBackend final : public Backend {
 public:
  VulkanBackend(const VulkanWindow& window, int client_w, int client_h, const RenderOptions& options)
      : window_(window), opts_(options), client_w_(std::max(client_w, 1)), client_h_(std::max(client_h, 1)) {
    create_instance();
    create_device();
    heap_.init(device_, physical_);
    create_layouts();
    create_frames();
    apply_fullscreen_mode();   // the window over the whole monitor first when fullscreen or exclusive is saved
    // The CRT beam simulator: decided before the swapchain, which it wants synced (FIFO) and short.
    beam_on_ = opts_.beam_sim && !opts_.crt && !render_passes_;
    if (opts_.beam_sim && !beam_on_)
      host::log("vulkan: the CRT beam simulator needs dynamic rendering (Vulkan 1.3) and no CRT mode; it is off");
    create_swapchain();
    scale_ = pick_scale();
    create_efb();
    prewarm_pipelines();
    host::log("vulkan: building the copy and window pipelines");
    host::log_flush();   // a driver that crashes in here leaves this line as the last one
    blit_vs_ = module(spirv_for(std::string("#define VERTEX 1\n") + kBlitShader, true));
    blit_ps_ = module(spirv_for(kBlitShader, false));
    copy_pipeline_ = blit_pipeline(VK_FORMAT_R8G8B8A8_UNORM);
    present_pipeline_ = blit_pipeline(swap_format_);
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    s.magFilter = s.minFilter = VK_FILTER_LINEAR; s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    s.maxLod = 0;
    check(vkCreateSampler(device_, &s, nullptr, &linear_), "sampler");
    s.magFilter = s.minFilter = VK_FILTER_NEAREST;
    check(vkCreateSampler(device_, &s, nullptr, &nearest_), "sampler");
    create_white();
    if (beam_on_) init_beam();
    g_vulkan_running = true;
    { std::error_code ec; std::filesystem::remove(shader_cache_dir() / "startup.pending", ec); }
    host::log("vulkan: %s, internal resolution EFB x%d (window %dx%d), %s", device_name_.c_str(), scale_, client_w_, client_h_,
              present_mode_ == VK_PRESENT_MODE_FIFO_KHR ? "vsync" : present_mode_ == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "immediate");
    start_pipeline_worker();   // last: a constructor that throws after this would leave the thread joinable
  }

  ~VulkanBackend() override {
    beam_presenter_.stop();      // first: its thread draws and presents
    beam_release(beam_pacer_);   // before anything: the game must not wait on a gone display
    if (!device_) return;
    stop_pipeline_worker();   // before anything it uses goes; what it finished joins the maps emptied below
    vkDeviceWaitIdle(device_);
    // Quitting: keep the caches and leave the device to Windows. NVIDIA's driver crashed inside
    // vkDestroyDevice as the game closed (RTX 3060, 0.9.96 reports), after everything was saved.
    if (host::process_ending()) {
      save_pipeline_recipes();
      if (pipeline_cache_) save_pipeline_cache();
      return;
    }
    for (auto& p : pipelines_) vkDestroyPipeline(device_, p.second, nullptr);
    for (auto& m : modules_) vkDestroyShaderModule(device_, m.second, nullptr);
    for (auto& t : textures_) destroy(t.second);
    for (auto& c : copies_) destroy(c.second);
    for (auto& f : frames_) { for (auto& img : f.dead) destroy(img); f.dead.clear(); }
    destroy(efb_color_); destroy(efb_depth_); destroy(msaa_color_); destroy(msaa_depth_); destroy(white_);
    for (auto& s : samplers_) vkDestroySampler(device_, s.second, nullptr);
    vkDestroySampler(device_, linear_, nullptr); vkDestroySampler(device_, nearest_, nullptr);
    vkDestroyPipeline(device_, copy_pipeline_, nullptr); vkDestroyPipeline(device_, present_pipeline_, nullptr);
    vkDestroyShaderModule(device_, blit_vs_, nullptr); vkDestroyShaderModule(device_, blit_ps_, nullptr);
    for (auto& f : frames_) { for (VkFramebuffer fb : f.dead_framebuffers) vkDestroyFramebuffer(device_, fb, nullptr); f.dead_framebuffers.clear(); }
    if (efb_framebuffer_) vkDestroyFramebuffer(device_, efb_framebuffer_, nullptr);
    destroy_beam();
    release_exclusive();
    destroy_swapchain();
    for (auto& f : frames_) {
      vkDestroyFence(device_, f.fence, nullptr);
      vkDestroySemaphore(device_, f.acquired, nullptr);
      vkDestroyDescriptorPool(device_, f.pool, nullptr);
      if (f.timers) vkDestroyQueryPool(device_, f.timers, nullptr);
      vkDestroyCommandPool(device_, f.commands, nullptr);
      vkDestroyBuffer(device_, f.ring.buffer, nullptr); vkFreeMemory(device_, f.ring.memory, nullptr);
    }
    if (readback_.buffer) { vkDestroyBuffer(device_, readback_.buffer, nullptr); vkFreeMemory(device_, readback_.memory, nullptr); }
    for (VkRenderPass p : {efb_pass_clear_, efb_pass_load_, copy_pass_, present_pass_}) if (p) vkDestroyRenderPass(device_, p, nullptr);
    vkDestroyPipelineLayout(device_, layout_, nullptr); vkDestroyPipelineLayout(device_, blit_layout_, nullptr);
    vkDestroyDescriptorSetLayout(device_, set_layout_, nullptr); vkDestroyDescriptorSetLayout(device_, blit_set_layout_, nullptr);
    save_pipeline_recipes();
    if (pipeline_cache_) { save_pipeline_cache(); vkDestroyPipelineCache(device_, pipeline_cache_, nullptr); }
    heap_.destroy();
    if (reflex_semaphore_) vkDestroySemaphore(device_, reflex_semaphore_, nullptr);
    vkDestroyDevice(device_, nullptr);
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (messenger_ && vkDestroyDebugUtilsMessengerEXT) vkDestroyDebugUtilsMessengerEXT(instance_, messenger_, nullptr);
    vkDestroyInstance(instance_, nullptr);
  }

  const RenderOptions* presentation_options() const override { return &opts_; }
  void resize(int w, int h) override { if (w > 0 && h > 0 && (w != client_w_ || h != client_h_)) { client_w_ = w; client_h_ = h; swapchain_dirty_ = true; } }
  void presentation_stats(uint32_t* frames, uint32_t* pipes, uint32_t* textures) const override {
    if (frames) *frames = presented_;
    if (pipes) *pipes = (uint32_t)pipelines_.size();
    if (textures) *textures = (uint32_t)(textures_.size() + copies_.size());
  }
  std::string profile_line() const override {
    char line[320];
    const double f = (double)std::max<uint64_t>(1, stat_frames_);
    std::snprintf(line, sizeof line, "vulkan per presented frame: acquire %.3f, present %.3f ms | %zu pipelines, %zu shader modules, %s",
                  1e3 * stat_acquire_ / f, 1e3 * stat_present_ / f, pipelines_.size(), modules_.size(),
                  present_mode_ == VK_PRESENT_MODE_FIFO_KHR ? "synced" : present_mode_ == VK_PRESENT_MODE_IMMEDIATE_KHR ? "immediate" : "mailbox");
    stat_acquire_ = stat_present_ = 0; stat_frames_ = 0;
    return line;
  }
  // NVIDIA Reflex (gx_core.h): on the game's thread at the start of each frame. The sleep signals the
  // timeline semaphore when the frame should start; the wait is bounded, so a swapchain remade or
  // lost meanwhile costs at most one late start.
  void reflex_frame_start(int mode, uint64_t frame) override {
    if (!reflex_on_) return;
    uint64_t wait_value = 0;
    {
      std::lock_guard<std::recursive_mutex> lock(reflex_mutex_);
      if (swapchain_ == VK_NULL_HANDLE || !reflex_swapchain_) return;
      if (mode != reflex_applied_.load()) {
        VkLatencySleepModeInfoNV sleep_mode{VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV};
        sleep_mode.lowLatencyMode = mode >= 1 ? VK_TRUE : VK_FALSE;
        sleep_mode.lowLatencyBoost = mode == 2 ? VK_TRUE : VK_FALSE;
        sleep_mode.minimumIntervalUs = 0;   // no frame limit: the host's 60 Hz clock sets the game's speed
        const VkResult r = set_latency_sleep_mode_(device_, swapchain_, &sleep_mode);
        reflex_applied_.store(mode);
        if (mode != reflex_logged_) {
          reflex_logged_ = mode;
          host::log("vulkan: NVIDIA Reflex %s%s", mode == 0 ? "off" : mode == 2 ? "on + boost" : "on",
                    r == VK_SUCCESS ? "" : " (the driver refused the sleep mode)");
        }
      }
      if (mode == 0) return;
      if (!reflex_sleep_wanted()) {   // markers only (gx_core.h)
        reflex_marker(VK_LATENCY_MARKER_SIMULATION_START_NV, frame);
        return;
      }
      VkLatencySleepInfoNV sleep{VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV};
      sleep.signalSemaphore = reflex_semaphore_;
      sleep.value = ++reflex_value_;
      if (latency_sleep_(device_, swapchain_, &sleep) == VK_SUCCESS) wait_value = sleep.value;
    }
    if (wait_value) {
      VkSemaphoreWaitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
      wait.semaphoreCount = 1; wait.pSemaphores = &reflex_semaphore_; wait.pValues = &wait_value;
      wait_semaphores_(device_, &wait, 50'000'000ull);   // 50 ms at most
    }
    reflex_marker(VK_LATENCY_MARKER_SIMULATION_START_NV, frame);
  }
  // One stage of a frame for the driver's Reflex timing, under the present id it is shown with.
  void reflex_marker(VkLatencyMarkerNV marker, uint64_t frame) {
    if (!reflex_on_ || frame == 0 || reflex_applied_.load() <= 0) return;
    std::lock_guard<std::recursive_mutex> lock(reflex_mutex_);
    if (swapchain_ == VK_NULL_HANDLE || !reflex_swapchain_) return;
    VkSetLatencyMarkerInfoNV info{VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV};
    info.presentID = frame; info.marker = marker;
    set_latency_marker_(device_, swapchain_, &info);
  }

  void submit_frame(const Frame& frame) override {
    if (PresentPacer* pacer = present_pacer()) pacer->frame_submitted();
    reflex_frame_id_ = gx::reflex_frame();   // the game frame this picture ends (gx::sync keeps them in step)
    reflex_marker(VK_LATENCY_MARKER_SIMULATION_END_NV, reflex_frame_id_);
    reflex_marker(VK_LATENCY_MARKER_RENDERSUBMIT_START_NV, reflex_frame_id_);
    if (in_frame_ && frame.commands.size() < done_commands_) done_commands_ = 0;   // a new start (gx::init) mid-frame
    if (!in_frame_) start_frame(frame, false);
    bool presented = false;
    try {
      if (!skip_rest_) {
        stage_vertices(frame, true);
        run_commands(frame, done_commands_, frame.commands.size(), &presented);
      }
    } catch (const std::runtime_error& e) {
      // The per-frame buffer ran out (a small one on a driver that could not map the full size):
      // the rest of this frame is not drawn; what was recorded is still submitted.
      if (++ring_overflows_ <= 3) host::log("%s; the rest of this frame was skipped", e.what());
    }
    end_frame(presented);
    trim();
    in_frame_ = false; done_commands_ = 0; skip_rest_ = false;
  }

  // CRT mode: the GPU starts on the frame while the game is still making it. Its work used to begin
  // only once the whole frame was recorded, after the game's, so the two ran one after the other
  // (an R7 240 with an 8 ms game step: 14 ms a frame for 1 vs 1, past what frame delay can plan).
  // Each part is recorded and submitted at once; the last part goes with the fence and the present.
  void submit_partial(const Frame& frame) override {
    if (!in_frame_ && !present_pacer() && !chunks_forced()) return;
    if (in_frame_ && frame.commands.size() < done_commands_) done_commands_ = 0;
    if (frame.commands.size() < done_commands_ + 2) return;
    size_t upto = frame.commands.size() - 1;   // the last draw may still take merged primitives
    for (size_t i = done_commands_; i < upto; ++i)   // never past a picture copy (submit_frame presents)
      if (frame.commands[i].kind == FrameCommand::Copy && frame.copies.at(frame.commands[i].index).to_xfb) { upto = i; break; }
    if (upto <= done_commands_) return;
    try {
      if (!in_frame_) start_frame(frame, true);
      if (skip_rest_ || acquired_) return;
      if (!stage_vertices(frame, false)) return;   // past the vertex region: the rest goes at the end
      run_commands(frame, done_commands_, upto, nullptr);
      done_commands_ = upto;
      send_part();
    } catch (const std::runtime_error& e) {
      if (++ring_overflows_ <= 3) host::log("%s; the rest of this frame was skipped", e.what());
      skip_rest_ = true;
    }
  }
  static bool chunks_forced() {
    static const bool on = [] { const char* v = std::getenv("MELEE_VULKAN_CHUNKS"); return v && *v == '1'; }();
    return on;
  }

  void start_frame(const Frame& frame, bool in_parts) {
    begin_frame(frame);
    if (uber_draws_) {   // the last frame's draws that the ubershaders drew while their own pipelines compiled
      if (uber_logged_ < 20 && ++uber_logged_)
        host::log("vulkan: %llu draws used the ubershaders while their own pipelines compiled%s", (unsigned long long)uber_draws_,
                  uber_logged_ == 20 ? " (no more of these lines this session)" : "");
      uber_draws_ = 0;
    }
    exact_frame_ = !frame_in_match(frame) &&
                   std::any_of(frame.copies.begin(), frame.copies.end(), [](const EfbCopy& c) { return !c.to_xfb; });
    if (in_parts && !frame_in_match(frame)) exact_frame_ = true;   // its copies are not known yet: build what draws need
    Frame_& f = frames_[slot_];
    // The frame's vertices go in this slot's ring: all at once at the end, or, sent in parts, into a
    // region set aside now and filled as the game adds them.
    vertex_buffer_ = f.ring.buffer; vertex_offset_ = 0;
    vertex_reserve_ = 0; staged_vertices_ = 0;
    if (in_parts) {
      const VkDeviceSize want = std::min<VkDeviceSize>(32ull << 20, f.ring.size / 3) / sizeof(Vertex) * sizeof(Vertex);
      if (want) { vertex_offset_ = ring_alloc(want, 16); vertex_reserve_ = want; }
    }
    in_frame_ = true; done_commands_ = 0; skip_rest_ = false;
  }

  // The vertices not yet in the ring. Into the region while they fit; at the end, if they do not, all
  // of them again in one piece (the parts already recorded keep the region, later draws bind the piece).
  bool stage_vertices(const Frame& frame, bool final) {
    Frame_& f = frames_[slot_];
    const size_t n = frame.vertices.size();
    if (vertex_reserve_ && n * sizeof(Vertex) <= vertex_reserve_) {
      if (n > staged_vertices_)
        std::memcpy(f.ring.mapped + vertex_offset_ + staged_vertices_ * sizeof(Vertex), frame.vertices.data() + staged_vertices_,
                    (n - staged_vertices_) * sizeof(Vertex));
      staged_vertices_ = n;
      return true;
    }
    if (!final) return false;
    if (n) {
      const VkDeviceSize at = ring_alloc(n * sizeof(Vertex), 16);
      std::memcpy(f.ring.mapped + at, frame.vertices.data(), n * sizeof(Vertex));
      vertex_offset_ = at;
    }
    vertex_reserve_ = 0; staged_vertices_ = n;
    return true;
  }

  void run_commands(const Frame& frame, size_t from, size_t to, bool* presented) {
    for (size_t i = from; i < to; ++i) {
      const auto& command = frame.commands[i];
      if (command.kind == FrameCommand::Draw) {
        draw(frame, frame.draws.at(command.index));
      } else {
        const auto& c = frame.copies.at(command.index);
        if (c.to_xfb) { if (presented && !*presented) { present(c, frame.test_fill); *presented = true; } }
        else copy(c);
        if (c.clear) clear(c);
      }
    }
  }

  // What is recorded so far goes to the GPU; recording goes on in the next pair of buffers. The GPU
  // runs the parts in order (one queue), and the frame's fence, on the last part, covers them all.
  void send_part() {
    Frame_& f = frames_[slot_];
    end_efb();
    check(vkEndCommandBuffer(f.upload), "end upload");
    check(vkEndCommandBuffer(f.cmd), "end part");
    VkCommandBuffer buffers[] = {f.upload, f.cmd};
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 2; submit.pCommandBuffers = buffers;
    { std::lock_guard<std::recursive_mutex> queue_lock(queue_mutex_); check(vkQueueSubmit(queue_, 1, &submit, VK_NULL_HANDLE), "submit part"); }
    if (f.buffers_used + 2 > f.buffers.size()) {
      VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
      alloc.commandPool = f.commands; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 2;
      VkCommandBuffer more[2];
      check(vkAllocateCommandBuffers(device_, &alloc, more), "command buffers");
      f.buffers.push_back(more[0]); f.buffers.push_back(more[1]);
    }
    f.upload = f.buffers[f.buffers_used]; f.cmd = f.buffers[f.buffers_used + 1];
    f.buffers_used += 2;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(f.upload, &begin), "begin upload");
    check(vkBeginCommandBuffer(f.cmd, &begin), "begin part");
    bound_pipeline_ = VK_NULL_HANDLE;
    ++parts_sent_;
  }

 private:
  // ---- The display, fullscreen ----
  // The beam simulator shows every refresh in order (FIFO): Immediate would tear its scan.
  bool synced_wanted() const { return opts_.vsync || beam_on_; }

  // The window over the whole monitor when fullscreen or exclusive fullscreen is wanted, as the
  // Direct3D renderers (apply_fullscreen_mode there); exclusive itself is the swapchain's (Windows).
  void apply_fullscreen_mode() {
    const bool want_window = opts_.fullscreen || opts_.exclusive_fullscreen;
    if (want_window != host::window_is_fullscreen()) host::window_set_fullscreen(want_window);
    if (opts_.exclusive_fullscreen && !fse_supported_ && !fse_logged_) {
      fse_logged_ = true;
      host::log("vulkan: exclusive fullscreen is not offered by this driver; borderless fullscreen instead");
    }
    const bool want_exclusive = opts_.exclusive_fullscreen && fse_supported_ && !fse_failed_;
    if (want_exclusive != want_exclusive_) { want_exclusive_ = want_exclusive; swapchain_dirty_ = true; }   // made again with or without the chain
  }
  void acquire_exclusive() {
    if (!vkAcquireFullScreenExclusiveModeEXT || !swapchain_ || fullscreen_state_.exclusive_active) return;
    VkResult r = VK_ERROR_INITIALIZATION_FAILED;
    fullscreen_state_.enter_exclusive([&] { r = vkAcquireFullScreenExclusiveModeEXT(device_, swapchain_); return r == VK_SUCCESS; });
    if (r == VK_SUCCESS) { fse_worked_ = true; host::log("vulkan: exclusive fullscreen"); return; }
    host::log("vulkan: exclusive fullscreen unavailable (%d); using borderless fullscreen", (int)r);
    fse_failed_ = true; want_exclusive_ = false; swapchain_dirty_ = true;   // made again without the chain
  }
  void release_exclusive() {
    if (!fullscreen_state_.exclusive_active || !vkReleaseFullScreenExclusiveModeEXT || !swapchain_) return;
    vkReleaseFullScreenExclusiveModeEXT(device_, swapchain_);
    fullscreen_state_.exclusive_active = false;
  }
  bool exclusive_lost(VkResult r) {
    if (r != VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) return false;
    fullscreen_state_.exclusive_active = false;
    host::log("vulkan: exclusive fullscreen was taken away (another window came up); it is entered again");
    return true;
  }
  // ---- GPU timers ----
  // This slot's previous frame is finished (its fence passed), so its timestamps are ready: read
  // without waiting. A frame that did not write a pair contributes nothing.
  void read_gpu_timers(int slot) {
    Frame_& f = frames_[slot];
    if (!f.timers || !(f.timer_mask & 1)) return;
    uint64_t ts[kTimers]{};
    if (vkGetQueryPoolResults(device_, f.timers, 0, kTimers, sizeof ts, ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    const uint64_t mask = timestamp_bits_ >= 64 ? ~0ull : ((1ull << timestamp_bits_) - 1);
    auto ms = [&](int a, int b) { const uint64_t d = (ts[b] - ts[a]) & mask; return (double)d * limits_.timestampPeriod * 1e-6; };
    if ((f.timer_mask & 9) == 9) { const double v = ms(0, 3); if (v >= 0 && v < 1000) { gpu_frame_ms_ += v; ++gpu_frame_samples_; gpu_frame_took(v); } }
    if ((f.timer_mask & 6) == 6) { const double v = ms(1, 2); if (v >= 0 && v < 1000) { gpu_present_ms_ += v; ++gpu_present_samples_; } }
  }
  // ---- Setup ----
  void create_instance() {
    if (!load_loader()) throw std::runtime_error("vulkan: no Vulkan loader on this system");
    uint32_t version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&version);
    instance_version_ = std::min<uint32_t>(version, VK_API_VERSION_1_3);
    std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME};
    extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
    // Optional instance extensions, by what the loader offers: surface capabilities 2 (exclusive
    // fullscreen needs it) and portability enumeration (MoltenVK behind the Vulkan loader on macOS
    // shows its device only with it).
    std::unordered_set<std::string> offered;
    {
      uint32_t n = 0; vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
      std::vector<VkExtensionProperties> props(n); vkEnumerateInstanceExtensionProperties(nullptr, &n, props.data());
      for (uint32_t i = 0; i < n; ++i) offered.insert(props[i].extensionName);
    }
    VkInstanceCreateFlags flags = 0;
    if (offered.count(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) { extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME); surface_caps2_on_ = true; }
    if (offered.count(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) { extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME); flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR; }
    // MELEE_VULKAN_VALIDATION=1 (tests and reports): Khronos' validation layer, its messages in the
    // log. Only when the layer is installed (the Vulkan SDK); a player never has it on by accident.
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    const bool validation = [] { const char* v = std::getenv("MELEE_VULKAN_VALIDATION"); return v && *v == '1'; }() &&
                            offered.count(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (validation) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "slippi-crt-recomp"; app.apiVersion = instance_version_;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.flags = flags;
    info.pApplicationInfo = &app; info.enabledExtensionCount = (uint32_t)extensions.size(); info.ppEnabledExtensionNames = extensions.data();
    if (validation) { info.enabledLayerCount = 1; info.ppEnabledLayerNames = layers; }
    VkResult created = vkCreateInstance(&info, nullptr, &instance_);
    if (created == VK_ERROR_LAYER_NOT_PRESENT && validation) {
      host::log("vulkan: MELEE_VULKAN_VALIDATION=1 but the validation layer is not installed; running without it");
      info.enabledLayerCount = 0; extensions.pop_back(); info.enabledExtensionCount = (uint32_t)extensions.size();
      created = vkCreateInstance(&info, nullptr, &instance_);
    } else if (validation) validation_on_ = true;
    check(created, "instance");
    load_instance(instance_);
    if (validation_on_ && vkCreateDebugUtilsMessengerEXT) {
      VkDebugUtilsMessengerCreateInfoEXT m{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
      m.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
      m.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
      m.pfnUserCallback = [](VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void*) -> VkBool32 {
        // Each distinct message once (by its id), so a per-draw complaint does not flood the log.
        static std::mutex mutex; static std::unordered_set<int32_t> seen;
        std::lock_guard<std::mutex> lock(mutex);
        if (seen.insert(data->messageIdNumber).second && seen.size() <= 200)
          host::log("vulkan validation %s: %s", severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "ERROR" : "warning",
                    data->pMessage ? std::string(data->pMessage).substr(0, 700).c_str() : "");
        return VK_FALSE;
      };
      if (vkCreateDebugUtilsMessengerEXT(instance_, &m, nullptr, &messenger_) == VK_SUCCESS) host::log("vulkan: validation layer on");
    }
    VkWin32SurfaceCreateInfoKHR s{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    s.hinstance = window_.display ? (HINSTANCE)window_.display : GetModuleHandleW(nullptr); s.hwnd = (HWND)window_.window;
    check(vkCreateWin32SurfaceKHR(instance_, &s, nullptr, &surface_), "window surface");
  }

  void create_device() {
    uint32_t count = 0; vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count); vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    int best = -1;
    bool luid_found = false;
    for (VkPhysicalDevice d : devices) {
      VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(d, &p);
      // CRT mode: the GPU that drives the CRT (its LUID, which Vulkan 1.1 reports), whatever else is here.
      bool luid_match = false;
      if (opts_.adapter_luid_set && vkGetPhysicalDeviceProperties2 && p.apiVersion >= VK_API_VERSION_1_1 &&
          instance_version_ >= VK_API_VERSION_1_1) {
        VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
        vkGetPhysicalDeviceProperties2(d, &p2);
        uint32_t low = 0; int32_t high = 0;
        std::memcpy(&low, id.deviceLUID, 4); std::memcpy(&high, id.deviceLUID + 4, 4);
        luid_match = id.deviceLUIDValid && low == opts_.adapter_luid_low && high == opts_.adapter_luid_high;
      }
      uint32_t qn = 0; vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
      std::vector<VkQueueFamilyProperties> qs(qn); vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
      for (uint32_t q = 0; q < qn; ++q) {
        VkBool32 present = VK_FALSE; vkGetPhysicalDeviceSurfaceSupportKHR(d, q, surface_, &present);
        if (!(qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !present) continue;
        // Discrete before integrated; a Vulkan 1.3 GPU before an older one of the same kind.
        int score = (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1) * 2 +
                    (p.apiVersion >= VK_API_VERSION_1_3 ? 1 : 0);
        if (luid_match) score += 100;
        if (score > best) {
          best = score; physical_ = d; queue_family_ = q; device_name_ = p.deviceName; limits_ = p.limits;
          queues_offered_ = qs[q].queueCount; timestamp_bits_ = qs[q].timestampValidBits; device_version_ = p.apiVersion; luid_found = luid_match;
        }
        break;
      }
    }
    if (!physical_) throw std::runtime_error("vulkan: no GPU that can draw to this window");
    if (opts_.adapter_luid_set && !luid_found) host::log("vulkan: the CRT's GPU was not found among the Vulkan devices; using %s", device_name_.c_str());
    // Vulkan 1.3 renders dynamically (no render pass objects); older devices take render passes and
    // their own SPIR-V (1.1 or 1.0). MELEE_VULKAN_RENDER_PASSES=1 runs that path on a 1.3 GPU too, to test it.
    const bool force_passes = [] { const char* v = std::getenv("MELEE_VULKAN_RENDER_PASSES"); return v && *v == '1'; }();
    render_passes_ = device_version_ < VK_API_VERSION_1_3 || instance_version_ < VK_API_VERSION_1_3 || force_passes;
    {
      const char* v = std::getenv("MELEE_VULKAN_SHADERS");
      const std::string want = v ? v : "";
      const bool vk11_ok = device_version_ >= VK_API_VERSION_1_1 && instance_version_ >= VK_API_VERSION_1_1;
      g_spirv_env.store(!render_passes_ ? 13 : (want == "vk11" && vk11_ok) ? 11 : want == "vk10" ? 12 : 10);
    }
    host::log("vulkan: %s, Vulkan %u.%u.%u (loader %u.%u), %s", device_name_.c_str(), VK_API_VERSION_MAJOR(device_version_),
              VK_API_VERSION_MINOR(device_version_), VK_API_VERSION_PATCH(device_version_), VK_API_VERSION_MAJOR(instance_version_),
              VK_API_VERSION_MINOR(instance_version_),
              !render_passes_ ? "dynamic rendering" : g_spirv_env.load() == 11 ? "render passes, Vulkan 1.1 shaders (optimized)"
              : g_spirv_env.load() == 12 ? "render passes, Vulkan 1.0 shaders (optimized)" : "render passes, Vulkan 1.0 shaders (plain)");
    VkPhysicalDeviceFeatures available{}; vkGetPhysicalDeviceFeatures(physical_, &available);
    VkPhysicalDeviceFeatures features{};
    features.samplerAnisotropy = available.samplerAnisotropy;
    anisotropy_supported_ = available.samplerAnisotropy;
    // Reads past the end of a buffer return zeros instead of faulting: on AMD's Linux driver such a
    // read lost the device ("GPUVM fault", then "submit failed") as a Training stage loaded.
    features.robustBufferAccess = available.robustBufferAccess;
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    if (vkGetPhysicalDeviceFeatures2 && !render_passes_) {
      VkPhysicalDeviceVulkan12Features have12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
      VkPhysicalDeviceVulkan13Features have13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
      have12.pNext = &have13;
      VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
      f2.pNext = &have12;
      vkGetPhysicalDeviceFeatures2(physical_, &f2);
      // The shader compiler turns HLSL's discard into demote-to-helper for Vulkan 1.3 (DXC), which
      // needs this feature; drivers drew it without, but the shaders were invalid.
      v13.shaderDemoteToHelperInvocation = have13.shaderDemoteToHelperInvocation;
    }
    v12.pNext = &v13;
    v13.dynamicRendering = VK_TRUE;
    // Optional device extensions, by what the driver offers: exclusive fullscreen, push descriptors.
    std::unordered_set<std::string> offered;
    {
      uint32_t n = 0; vkEnumerateDeviceExtensionProperties(physical_, nullptr, &n, nullptr);
      std::vector<VkExtensionProperties> props(n); vkEnumerateDeviceExtensionProperties(physical_, nullptr, &n, props.data());
      for (uint32_t i = 0; i < n; ++i) offered.insert(props[i].extensionName);
    }
    std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    if (surface_caps2_on_ && offered.count(VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME)) { extensions.push_back(VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME); fse_supported_ = true; }
    // Each draw's constants, textures and samplers written straight into the command buffer
    // (vkCmdPushDescriptorSetKHR) instead of a descriptor set allocated and written for every draw:
    // less work per draw, and no limit on draws a frame. MELEE_VULKAN_PUSH_DESCRIPTORS=0 for A/B.
    static const bool push_wanted = [] { const char* v = std::getenv("MELEE_VULKAN_PUSH_DESCRIPTORS"); return !(v && *v == '0'); }();
    if (push_wanted && offered.count(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME)) { extensions.push_back(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME); push_descriptors_on_ = true; }
    if (offered.count("VK_KHR_portability_subset")) extensions.push_back("VK_KHR_portability_subset");
    // NVIDIA Reflex (VK_NV_low_latency2): the driver's low-latency sleep and its frame markers, which
    // name each frame by the id it is presented with (VK_KHR_present_id). The sleep signals a timeline
    // semaphore (Vulkan 1.2), so a device on render passes (1.0/1.1) has none.
    VkPhysicalDevicePresentIdFeaturesKHR present_id_feature{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    if (!render_passes_ && vkGetPhysicalDeviceFeatures2 && offered.count(VK_NV_LOW_LATENCY_2_EXTENSION_NAME) &&
        offered.count(VK_KHR_PRESENT_ID_EXTENSION_NAME)) {
      VkPhysicalDevicePresentIdFeaturesKHR have_id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
      VkPhysicalDeviceVulkan12Features have12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
      have12.pNext = &have_id;
      VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
      f2.pNext = &have12;
      vkGetPhysicalDeviceFeatures2(physical_, &f2);
      if (have_id.presentId && have12.timelineSemaphore) {
        extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        extensions.push_back(VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
        v12.timelineSemaphore = VK_TRUE;
        present_id_feature.presentId = VK_TRUE;
        present_id_feature.pNext = v13.pNext;
        v13.pNext = &present_id_feature;
        reflex_on_ = true;
      }
    }
    // The beam simulator's thread presents from a queue of its own where there are two, ahead of the game's work: a
    // game frame that keeps the GPU busy for longer than a refresh would hold refreshes up otherwise.
    const bool two_queues = opts_.beam_sim && !opts_.crt && queues_offered_ > 1;
    const float priority[2] = {two_queues ? 0.5f : 1.0f, 1.0f};
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = queue_family_; queue.queueCount = two_queues ? 2 : 1; queue.pQueuePriorities = priority;
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    // The 1.2/1.3 feature structures only for a device that has them (a 1.1 driver rejects them).
    info.pNext = render_passes_ ? nullptr : &v12; info.queueCreateInfoCount = 1; info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = (uint32_t)extensions.size(); info.ppEnabledExtensionNames = extensions.data(); info.pEnabledFeatures = &features;
    check(vkCreateDevice(physical_, &info, nullptr, &device_), "device");
    load_device(device_);
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
    beam_queue_ = queue_;
    if (two_queues) vkGetDeviceQueue(device_, queue_family_, 1, &beam_queue_);
    if (!vkCmdPushDescriptorSetKHR) push_descriptors_on_ = false;
    if (reflex_on_) {
      set_latency_sleep_mode_ = (PFN_vkSetLatencySleepModeNV)vkGetDeviceProcAddr(device_, "vkSetLatencySleepModeNV");
      latency_sleep_ = (PFN_vkLatencySleepNV)vkGetDeviceProcAddr(device_, "vkLatencySleepNV");
      set_latency_marker_ = (PFN_vkSetLatencyMarkerNV)vkGetDeviceProcAddr(device_, "vkSetLatencyMarkerNV");
      wait_semaphores_ = (PFN_vkWaitSemaphores)vkGetDeviceProcAddr(device_, "vkWaitSemaphores");
      if (!wait_semaphores_) wait_semaphores_ = (PFN_vkWaitSemaphores)vkGetDeviceProcAddr(device_, "vkWaitSemaphoresKHR");
      reflex_on_ = set_latency_sleep_mode_ && latency_sleep_ && set_latency_marker_ && wait_semaphores_;
      if (reflex_on_) {
        VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE; type.initialValue = 0;
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        sem.pNext = &type;
        reflex_on_ = vkCreateSemaphore(device_, &sem, nullptr, &reflex_semaphore_) == VK_SUCCESS;
      }
    }
    host::log("vulkan: NVIDIA Reflex %s", reflex_on_ ? "available (VK_NV_low_latency2)"
                                                     : "not offered (needs an NVIDIA GPU and driver with VK_NV_low_latency2)");
    host::log("vulkan: draw bindings %s", push_descriptors_on_ ? "pushed with each draw" : "in a descriptor set per draw");
    host::log("vulkan: exclusive fullscreen %s", fse_supported_ ? "available" : "not offered");
    // A start that died while building pipelines (a 0.9.86 Intel Mesa player segfaulted inside
    // vkCreateGraphicsPipelines, every start) left this marker behind: the cached pipelines, recipes
    // and SPIR-V are then cleared and built anew, so a bad cache costs one crash, not every start.
    // The marker counts the unfinished starts: at two, main.cpp starts on the default renderer.
    {
      std::error_code ec;
      const auto marker = shader_cache_dir() / "startup.pending";
      const int failed = vulkan_failed_starts();
      if (failed > 0) {
        host::log("vulkan: the last start did not finish; clearing the Vulkan shader cache");
        for (const auto& entry : std::filesystem::directory_iterator(shader_cache_dir(), ec))
          std::filesystem::remove(entry.path(), ec);
      }
      std::ofstream(marker, std::ios::binary) << (failed + 1);
    }
    VkPipelineCacheCreateInfo cache{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    std::ifstream f(shader_cache_dir() / "pipelines.bin", std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(f)), {});
    cache.initialDataSize = data.size(); cache.pInitialData = data.empty() ? nullptr : data.data();
    if (vkCreatePipelineCache(device_, &cache, nullptr, &pipeline_cache_) != VK_SUCCESS) {
      cache.initialDataSize = 0; cache.pInitialData = nullptr;
      vkCreatePipelineCache(device_, &cache, nullptr, &pipeline_cache_);
    }
  }

  void save_pipeline_cache() {
    size_t size = 0;
    if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, nullptr) != VK_SUCCESS || !size) return;
    std::string data(size, '\0');
    if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, data.data()) != VK_SUCCESS) return;
    std::ofstream f(shader_cache_dir() / "pipelines.bin", std::ios::binary);
    f.write(data.data(), (std::streamsize)size);
  }

  void create_layouts() {
    // Pushed bindings cannot be dynamic uniform buffers: the constants' place in the ring then goes
    // in each write instead of a dynamic offset. The shaders are the same either way.
    const VkDescriptorType constants = push_descriptors_on_ ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    VkDescriptorSetLayoutBinding b[5]{};
    b[0] = {kBindingVS, constants, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    b[1] = {kBindingPS, constants, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    b[2] = {kBindingTex, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    b[3] = {kBindingSamp, VK_DESCRIPTOR_TYPE_SAMPLER, 8, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    b[4] = {kBindingUber, constants, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};   // the ubershaders' block
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 5; li.pBindings = b;
    if (push_descriptors_on_) li.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    check(vkCreateDescriptorSetLayout(device_, &li, nullptr, &set_layout_), "descriptor layout");
    li.flags = 0;
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1; pl.pSetLayouts = &set_layout_;
    check(vkCreatePipelineLayout(device_, &pl, nullptr, &layout_), "pipeline layout");
    VkDescriptorSetLayoutBinding bb[2]{};
    bb[0] = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bb[1] = {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    li.bindingCount = 2; li.pBindings = bb;
    check(vkCreateDescriptorSetLayout(device_, &li, nullptr, &blit_set_layout_), "descriptor layout");
    VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(BlitConstants)};
    pl.pSetLayouts = &blit_set_layout_; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &push;
    check(vkCreatePipelineLayout(device_, &pl, nullptr, &blit_layout_), "pipeline layout");
  }

  void create_frames() {
    for (auto& f : frames_) {
      VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
      pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT; pool.queueFamilyIndex = queue_family_;
      check(vkCreateCommandPool(device_, &pool, nullptr, &f.commands), "command pool");
      VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
      alloc.commandPool = f.commands; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 2;
      VkCommandBuffer buffers[2];
      check(vkAllocateCommandBuffers(device_, &alloc, buffers), "command buffers");
      f.upload = buffers[0]; f.cmd = buffers[1];
      f.buffers = {buffers[0], buffers[1]};
      VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
      check(vkCreateFence(device_, &fence, nullptr, &f.fence), "fence");
      VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      check(vkCreateSemaphore(device_, &sem, nullptr, &f.acquired), "semaphore");
      VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 3 * 8192}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8 * 8192 + 64},
                                      {VK_DESCRIPTOR_TYPE_SAMPLER, 8 * 8192 + 64}};
      VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
      dp.maxSets = 8192 + 64; dp.poolSizeCount = 3; dp.pPoolSizes = sizes;
      check(vkCreateDescriptorPool(device_, &dp, nullptr, &f.pool), "descriptor pool");
      f.ring = mapped_buffer(kRingBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                                         VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
      // GPU timers: frame start, present pass start and end, frame end (read a slot later, never waited on).
      if (timestamp_bits_ && limits_.timestampPeriod > 0 && vkCreateQueryPool) {
        VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        q.queryType = VK_QUERY_TYPE_TIMESTAMP; q.queryCount = kTimers;
        if (vkCreateQueryPool(device_, &q, nullptr, &f.timers) != VK_SUCCESS) f.timers = VK_NULL_HANDLE;
      }
    }
  }

  // A host-visible buffer the CPU writes through. Some drivers (Mesa's lavapipe under WSL) report a
  // successful vkMapMemory and hand back MAP_FAILED for a large allocation, so the pointer is checked,
  // other host-visible memory types are tried, and the per-frame ring may shrink (to 24 MB) before
  // giving up, which makes the game fall back to another renderer instead of writing through it.
  Buffer mapped_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool may_shrink) {
    VkPhysicalDeviceMemoryProperties props; vkGetPhysicalDeviceMemoryProperties(physical_, &props);
    const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (VkDeviceSize bytes = size; bytes >= (may_shrink ? (24ull << 20) : size); bytes /= 2) {
      Buffer b; b.size = bytes;
      VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bi.size = bytes; bi.usage = usage;
      check(vkCreateBuffer(device_, &bi, nullptr, &b.buffer), "buffer");
      VkMemoryRequirements req; vkGetBufferMemoryRequirements(device_, b.buffer, &req);
      for (uint32_t t = 0; t < props.memoryTypeCount; ++t) {
        if (!(req.memoryTypeBits & (1u << t)) || (props.memoryTypes[t].propertyFlags & want) != want) continue;
        VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, t};
        if (vkAllocateMemory(device_, &mi, nullptr, &b.memory) != VK_SUCCESS) continue;
        void* p = nullptr;
        if (vkBindBufferMemory(device_, b.buffer, b.memory, 0) == VK_SUCCESS &&
            vkMapMemory(device_, b.memory, 0, req.size, 0, &p) == VK_SUCCESS && p && p != reinterpret_cast<void*>(~uintptr_t(0))) {
          b.mapped = static_cast<uint8_t*>(p);
          if (bytes != size) host::log("vulkan: per-frame buffer %llu MB (the driver could not map %llu MB)", (unsigned long long)(bytes >> 20), (unsigned long long)(size >> 20));
          return b;
        }
        vkFreeMemory(device_, b.memory, nullptr); b.memory = VK_NULL_HANDLE;
      }
      vkDestroyBuffer(device_, b.buffer, nullptr);
      if (!may_shrink) break;
    }
    throw std::runtime_error("vulkan: the driver could not map a host-visible buffer");
  }

  void create_swapchain() {
    if (window_.drawable_size) window_.drawable_size(&client_w_, &client_h_);
    VkSurfaceCapabilitiesKHR caps; check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps), "surface capabilities");
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) extent = {(uint32_t)client_w_, (uint32_t)client_h_};
    extent.width = std::clamp(extent.width, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(extent.height, caps.minImageExtent.height, caps.maxImageExtent.height);
    if (!extent.width || !extent.height) { swapchain_dirty_ = true; return; }   // minimized: try again later
    uint32_t n = 0; vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n); vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, formats.data());
    VkSurfaceFormatKHR format = formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats[0];
    for (const auto& f : formats)
      if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { format = f; break; }
    if (swap_format_ != VK_FORMAT_UNDEFINED && format.format != swap_format_) format.format = swap_format_;   // the present pipeline was built for it
    swap_format_ = format.format;
    // Exclusive fullscreen (Windows, VK_EXT_full_screen_exclusive): the swapchain is made with the
    // application-controlled chain and the mode acquired after it; a refusal falls back to borderless
    // fullscreen for the session, as the Direct3D renderers do.
    const bool exclusive = want_exclusive_;
    std::vector<VkPresentModeKHR> modes;
    VkSurfaceFullScreenExclusiveInfoEXT fse{VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT};
    VkSurfaceFullScreenExclusiveWin32InfoEXT fse_win32{VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_WIN32_INFO_EXT};
    fse.fullScreenExclusive = VK_FULL_SCREEN_EXCLUSIVE_APPLICATION_CONTROLLED_EXT;
    fse_win32.hmonitor = MonitorFromWindow((HWND)window_.window, MONITOR_DEFAULTTONEAREST);
    fse.pNext = &fse_win32;
    if (exclusive && vkGetPhysicalDeviceSurfacePresentModes2EXT) {
      VkPhysicalDeviceSurfaceInfo2KHR si{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, &fse, surface_};
      if (vkGetPhysicalDeviceSurfacePresentModes2EXT(physical_, &si, &n, nullptr) == VK_SUCCESS && n) {
        modes.resize(n); vkGetPhysicalDeviceSurfacePresentModes2EXT(physical_, &si, &n, modes.data());
      }
    }
    if (modes.empty()) {
      vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &n, nullptr);
      modes.resize(n); vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &n, modes.data());
    }
    auto has = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
    // Synced (FIFO) with V-Sync on, and on a display that follows the frames (tear_free_, from the
    // presentation loop): there a frame starts its own refresh, so syncing costs nothing under the
    // refresh and a frame that comes a little early waits instead of tearing. Otherwise IMMEDIATE,
    // which is what DXGI_PRESENT_ALLOW_TEARING gives the Direct3D renderers; MAILBOX only where
    // IMMEDIATE is not offered. A change of either asks for the swapchain again (present()).
    present_synced_ = synced_wanted();
    present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    if (!present_synced_) present_mode_ = has(VK_PRESENT_MODE_IMMEDIATE_KHR) ? VK_PRESENT_MODE_IMMEDIATE_KHR : has(VK_PRESENT_MODE_MAILBOX_KHR) ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    if (exclusive) info.pNext = &fse;
    info.surface = surface_;
    // V-Sync and the beam simulator (FIFO): 2, one shown and at most one in line, as Direct3D's frame latency
    // of 1; with 3 a late frame left two in line for good, a refresh more of delay (docs/codebase-notes.md, "Why
    // V-Sync adds latency").
    const uint32_t wanted_images = present_synced_ && !beam_on_ ? 2u : 3u;   // the beam: two refreshes in line, so that one drawn late is not one lost
    info.minImageCount = std::max(caps.minImageCount, wanted_images);
    if (caps.maxImageCount) info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    info.imageFormat = format.format; info.imageColorSpace = format.colorSpace; info.imageExtent = extent;
    info.imageArrayLayers = 1; info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; info.presentMode = present_mode_; info.clipped = VK_TRUE;
    // The old swapchain gives exclusive fullscreen back before it is retired: releasing it afterwards
    // is not allowed (a retired swapchain), and leaving exclusive fullscreen that way (Alt+Enter, a
    // settings change) left the display black, in a window and in fullscreen again. present() has
    // waited for the GPU (idle()) before this.
    release_exclusive();
    info.oldSwapchain = swapchain_;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    // NVIDIA Reflex: the swapchain is made with latency mode, which its sleep and markers need. The
    // game's thread sleeps on this swapchain (reflex_frame_start), so it changes under reflex_mutex_.
    std::lock_guard<std::recursive_mutex> reflex_lock(reflex_mutex_);
    VkSwapchainLatencyCreateInfoNV latency{VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV};
    bool with_latency = reflex_on_;
    if (with_latency) { latency.latencyModeEnable = VK_TRUE; latency.pNext = info.pNext; info.pNext = &latency; }
    VkResult made = vkCreateSwapchainKHR(device_, &info, nullptr, &created);
    if (made != VK_SUCCESS && with_latency) {
      // A driver that will not take it with this present mode: the swapchain as before, no Reflex.
      info.pNext = latency.pNext; with_latency = false;
      host::log("vulkan: NVIDIA Reflex off for this swapchain (the driver refused latency mode: %d)", (int)made);
      made = vkCreateSwapchainKHR(device_, &info, nullptr, &created);
    }
    check(made, "swapchain");
    destroy_swapchain();
    swapchain_ = created; swap_extent_ = extent;
    reflex_swapchain_ = with_latency;
    reflex_applied_.store(-1);     // the sleep mode belongs to the swapchain: set again at the next frame start
    reflex_last_present_ = 0;      // present ids count per swapchain
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr);
    swap_images_.resize(n); vkGetSwapchainImagesKHR(device_, swapchain_, &n, swap_images_.data());
    for (VkImage image : swap_images_) {
      VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
      v.image = image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = swap_format_;
      v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      VkImageView view; check(vkCreateImageView(device_, &v, nullptr, &view), "swapchain view");
      swap_views_.push_back(view);
      if (render_passes_) {
        if (!present_pass_) present_pass_ = make_color_pass(swap_format_, VK_ATTACHMENT_LOAD_OP_CLEAR);
        swap_framebuffers_.push_back(make_framebuffer(present_pass_, &view, 1, extent.width, extent.height));
      }
      VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      VkSemaphore done; check(vkCreateSemaphore(device_, &sem, nullptr, &done), "semaphore");
      swap_done_.push_back(done);
    }
    swapchain_dirty_ = false;
    if (beam_on_ && beam_layout_) beam_resize();   // the composed pictures follow the window's size (beam_layout_: after init_beam)
    if (exclusive) acquire_exclusive();   // last: a refusal marks the swapchain dirty, to be made again plain
  }
  void destroy_swapchain() {
    std::lock_guard<std::recursive_mutex> reflex_lock(reflex_mutex_);
    reflex_swapchain_ = false;
    for (VkFramebuffer fb : swap_framebuffers_) vkDestroyFramebuffer(device_, fb, nullptr);
    swap_framebuffers_.clear();
    for (VkImageView v : swap_views_) vkDestroyImageView(device_, v, nullptr);
    for (VkSemaphore s : swap_done_) vkDestroySemaphore(device_, s, nullptr);
    swap_views_.clear(); swap_done_.clear(); swap_images_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
  }

  int pick_scale() const {
    const int ssaa = std::clamp(opts_.ssaa, 1, 4);
    const int max_scale = 16;
    if (opts_.efb_scale > 0) return std::clamp(opts_.efb_scale * ssaa, 1, max_scale);
    const float aspect = 73.0f / 60.0f;
    float vw = (float)client_w_, vh = vw / aspect;
    if (vh > client_h_) { vh = (float)client_h_; vw = vh * aspect; }
    const int s = std::max((int)std::ceil(vw / (480.0f * aspect)), (int)std::ceil(vh / 480.0f));
    return std::clamp(s * ssaa, 1, max_scale);
  }

  VkSampleCountFlagBits supported_samples(int wanted) const {
    const VkSampleCountFlags ok = limits_.framebufferColorSampleCounts & limits_.framebufferDepthSampleCounts;
    for (int n = std::clamp(wanted, 1, 8); n > 1; n /= 2)
      if (ok & VkSampleCountFlags(n)) return VkSampleCountFlagBits(n);
    return VK_SAMPLE_COUNT_1_BIT;
  }

  // ---- Images ----
  Image make_image(uint32_t w, uint32_t h, uint32_t levels, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                   VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) {
    Image img; img.width = w; img.height = h; img.levels = levels; img.format = format;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D; info.format = format; info.extent = {w, h, 1}; info.mipLevels = levels; info.arrayLayers = 1;
    info.samples = samples; info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_, &info, nullptr, &img.image), "image");
    VkMemoryRequirements req; vkGetImageMemoryRequirements(device_, img.image, &req);
    img.memory = heap_.allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(vkBindImageMemory(device_, img.image, img.memory.memory, img.memory.offset), "image bind");
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    v.image = img.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = format; v.subresourceRange = {aspect, 0, levels, 0, 1};
    check(vkCreateImageView(device_, &v, nullptr, &img.view), "image view");
    img.bytes = req.size;
    return img;
  }
  void destroy(Image& img) {
    if (img.framebuffer) vkDestroyFramebuffer(device_, img.framebuffer, nullptr);
    if (img.view) vkDestroyImageView(device_, img.view, nullptr);
    if (img.image) vkDestroyImage(device_, img.image, nullptr);
    if (img.image) heap_.release(img.memory);
    img = Image{};
  }
  // An image the GPU may still read this frame or the frames in flight goes when this slot comes round again.
  void idle() { std::scoped_lock queue_lock(queue_mutex_, beam_queue_mutex_); vkDeviceWaitIdle(device_); }
  void retire(Image& img) { if (img.image) frames_[slot_].dead.push_back(img); img = Image{}; }

  static void barrier(VkCommandBuffer cmd, Image& img, VkImageLayout to, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT) {
    if (img.layout == to) return;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = img.layout; b.newLayout = to; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img.image; b.subresourceRange = {aspect, 0, img.levels, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    img.layout = to;
  }
  static void raw_barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from; b.newLayout = to; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  }

  void create_efb() {
    width_ = EFB_WIDTH * scale_; height_ = EFB_HEIGHT * scale_;
    efb_color_ = make_image(width_, height_, 1, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    efb_depth_ = make_image(width_, height_, 1, VK_FORMAT_D32_SFLOAT,
                            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    // MSAA: the draws go to multisampled copies, resolved into the images above (colour averaged,
    // depth from sample 0) whenever an EFB pass ends, which is before every copy and present.
    // Not on the render-pass path: its depth resolve needs Vulkan 1.2 (and CRT mode draws 1x anyway).
    samples_ = render_passes_ ? VK_SAMPLE_COUNT_1_BIT : supported_samples(opts_.msaa);
    if (render_passes_ && opts_.msaa > 1 && !msaa_logged_) { msaa_logged_ = true; host::log("vulkan: MSAA needs Vulkan 1.3 here; drawing without it"); }
    if (render_passes_) {
      if (!efb_pass_clear_) {
        efb_pass_clear_ = make_efb_pass(VK_ATTACHMENT_LOAD_OP_CLEAR);
        efb_pass_load_ = make_efb_pass(VK_ATTACHMENT_LOAD_OP_LOAD);
        copy_pass_ = make_color_pass(VK_FORMAT_R8G8B8A8_UNORM, VK_ATTACHMENT_LOAD_OP_DONT_CARE);
      }
      if (efb_framebuffer_) frames_[slot_].dead_framebuffers.push_back(efb_framebuffer_);
      const VkImageView views[] = {efb_color_.view, efb_depth_.view};
      efb_framebuffer_ = make_framebuffer(efb_pass_load_, views, 2, width_, height_);
    }
    if (samples_ != VK_SAMPLE_COUNT_1_BIT) {
      msaa_color_ = make_image(width_, height_, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, samples_);
      msaa_depth_ = make_image(width_, height_, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, samples_);
    }
    msaa_applied_ = opts_.msaa;
    if (samples_ != VK_SAMPLE_COUNT_1_BIT) host::log("vulkan: %dx MSAA", (int)samples_);
    efb_cleared_ = false;
  }

  void create_white() {
    white_ = make_image(1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    pending_white_ = true;
  }

  // ---- Frame ----
  struct SetKeyHash {
    size_t operator()(const std::array<uint64_t, 16>& k) const {
      uint64_t h = 1469598103934665603ull;
      for (uint64_t v : k) h = (h ^ v) * 1099511628211ull;
      return (size_t)h;
    }
  };
  struct Frame_ {
    VkCommandPool commands = VK_NULL_HANDLE;
    VkCommandBuffer upload = VK_NULL_HANDLE, cmd = VK_NULL_HANDLE;   // the pair being recorded
    // Every pair from the pool: the first is the frame's own; more are taken when the frame is sent
    // to the GPU in parts (submit_partial), and all go back with the pool's reset.
    std::vector<VkCommandBuffer> buffers;
    size_t buffers_used = 0;
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    Buffer ring;
    std::vector<Image> dead;
    std::vector<std::pair<VkBuffer, VkDeviceMemory>> dead_buffers;
    std::vector<VkFramebuffer> dead_framebuffers;   // an old EFB's (rebuild_efb), gone with this slot's frame
    // Descriptor sets written this frame, by their textures and samplers (the constants are dynamic
    // offsets, so a set depends on nothing else): draws with the same textures share one.
    std::unordered_map<std::array<uint64_t, 16>, VkDescriptorSet, SetKeyHash> sets;
    bool uploads = false;
    VkQueryPool timers = VK_NULL_HANDLE;
    uint32_t timer_mask = 0;   // which timestamps this slot's frame wrote (bit i: query i)
  };
  static constexpr uint32_t kTimers = 4;

  VkDeviceSize ring_alloc(VkDeviceSize bytes, VkDeviceSize align) {
    Buffer& r = frames_[slot_].ring;
    const VkDeviceSize at = (r.used + align - 1) / align * align;
    if (at + bytes > r.size) throw std::runtime_error("vulkan: a frame needed more than the per-frame buffer");
    r.used = at + bytes;
    return at;
  }

  void begin_frame(const Frame& frame) {
    slot_ = (slot_ + 1) % kFrames;
    Frame_& f = frames_[slot_];
    acquire_wait_ = 0;   // a frame that presents nothing waited for nothing
    // The frames still running on the GPU when this one starts: the queue depth the player feels.
    unsigned queued = 0;
    for (const auto& other : frames_) if (vkGetFenceStatus && vkGetFenceStatus(device_, other.fence) == VK_NOT_READY) ++queued;
    vkWaitForFences(device_, 1, &f.fence, VK_TRUE, UINT64_MAX);
    read_gpu_timers(slot_);
    if (++frame_counter_ % 300 == 0) {
      // As Direct3D 12's line: what a "gets laggier the longer I play" report needs.
      host::log("gpu: %.2f ms/frame (present pass %.2f), %u frames queued, textures %zu, pipelines %zu",
                gpu_frame_samples_ ? gpu_frame_ms_ / gpu_frame_samples_ : 0.0, gpu_present_samples_ ? gpu_present_ms_ / gpu_present_samples_ : 0.0,
                queued, textures_.size() + copies_.size(), pipelines_.size());
      gpu_frame_ms_ = gpu_present_ms_ = 0; gpu_frame_samples_ = gpu_present_samples_ = 0;
    }
    for (auto& img : f.dead) destroy(img);
    f.dead.clear();
    for (VkFramebuffer fb : f.dead_framebuffers) vkDestroyFramebuffer(device_, fb, nullptr);
    f.dead_framebuffers.clear();
    for (auto& b : f.dead_buffers) { vkDestroyBuffer(device_, b.first, nullptr); vkFreeMemory(device_, b.second, nullptr); }
    f.dead_buffers.clear();
    vkResetCommandPool(device_, f.commands, 0);
    f.upload = f.buffers[0]; f.cmd = f.buffers[1]; f.buffers_used = 2;
    vkResetDescriptorPool(device_, f.pool, 0);
    f.sets.clear();
    f.ring.used = 0; f.uploads = false;
    ++sequence_;
    if (async_pipelines_) { integrate_pipelines(); maybe_save_caches(); }
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(f.upload, &begin), "begin upload");
    check(vkBeginCommandBuffer(f.cmd, &begin), "begin frame");
    f.timer_mask = 0;
    if (f.timers) {
      vkCmdResetQueryPool(f.upload, f.timers, 0, kTimers);
      vkCmdWriteTimestamp(f.upload, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, f.timers, 0);
      f.timer_mask |= 1;
    }
    rendering_ = false;
    if (pending_white_) {
      const uint32_t white = 0xFFFFFFFFu;
      upload_level(white_, 0, 1, 1, &white);
      finish_upload(white_);
      pending_white_ = false;
    }
    // Alt+Enter, and coming back from Alt+Tab in exclusive fullscreen (Windows left it; it is
    // entered again), as the Direct3D renderers handle them.
    // From either fullscreen it goes to a window (both off: exclusive alone left a borderless one
    // when fullscreen was set too); from a window back to the fullscreen it came from.
    if (host::window_take_fullscreen_toggle()) {
      if (opts_.exclusive_fullscreen || opts_.fullscreen || host::window_is_fullscreen()) {
        toggle_exclusive_ = opts_.exclusive_fullscreen;
        opts_.exclusive_fullscreen = false; opts_.fullscreen = false;
      } else if (toggle_exclusive_) opts_.exclusive_fullscreen = true;
      else opts_.fullscreen = true;
      apply_fullscreen_mode();
    }
    // A window takes the picture's shape (no bars); fullscreen, CRT mode and Stretch keep theirs.
    host::window_set_aspect(opts_.crt || opts_.fullscreen || opts_.exclusive_fullscreen || opts_.aspect == AspectMode::Stretch
                                ? 0.0f : presented_aspect(opts_, client_w_, client_h_));
    if (host::window_take_activation() && opts_.exclusive_fullscreen) {
      if (fse_worked_) fse_failed_ = false;   // refused only while the display was gone: asked for again
      apply_fullscreen_mode();
    }
    // The internal scale follows the window (auto scale) and the MSAA setting, whoever changed them:
    // Alt+Enter, or a drag of the window edge (resize()).
    if (pick_scale() != scale_ || opts_.msaa != msaa_applied_) rebuild_efb();
    if (opts_.anisotropy != anisotropy_applied_) {
      anisotropy_applied_ = opts_.anisotropy;
      idle();
      for (auto& s : samplers_) vkDestroySampler(device_, s.second, nullptr);
      samplers_.clear();
    }
    if (!efb_cleared_) {
      barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      barrier(f.cmd, efb_depth_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
      begin_efb(true);
      efb_cleared_ = true;
    }
  }

  void end_frame(bool presented) {
    Frame_& f = frames_[slot_];
    end_efb();
    if (f.timers) { vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, f.timers, 3); f.timer_mask |= 8; }
    check(vkEndCommandBuffer(f.upload), "end upload");
    check(vkEndCommandBuffer(f.cmd), "end frame");
    VkCommandBuffer buffers[] = {f.upload, f.cmd};
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 2; submit.pCommandBuffers = buffers;
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (presented && acquired_) {
      submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &f.acquired; submit.pWaitDstStageMask = &wait_stage;
      submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &swap_done_[image_index_];
    }
    // Reflex: the submit that ends in this frame's present carries its id (the driver times the GPU work by it).
    const bool reflex_present = presented && acquired_ && reflex_swapchain_ && reflex_applied_.load() > 0 &&
                                reflex_frame_id_ > reflex_last_present_;
    VkLatencySubmissionPresentIdNV latency_submit{VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV};
    if (reflex_present) { latency_submit.presentID = reflex_frame_id_; submit.pNext = &latency_submit; }
    vkResetFences(device_, 1, &f.fence);
    const VkResult submitted = [&] { std::lock_guard<std::recursive_mutex> queue_lock(queue_mutex_); return vkQueueSubmit(queue_, 1, &submit, f.fence); }();
    reflex_marker(VK_LATENCY_MARKER_RENDERSUBMIT_END_NV, reflex_frame_id_);
    const bool paced = presented && (acquired_ || tapped_);   // tapped: the MiSTer takes it, shown here or not
    if (PresentPacer* p = paced ? present_pacer() : nullptr) p->gpu_submitted();
    if (submitted == VK_ERROR_DEVICE_LOST) {
      // The driver lost the GPU (a Linux AMD player: "GPUVM fault" as every Training stage loaded, on
      // 0.9.93 and 0.9.95; OpenGL drew it). Counted as two failed starts: the next launch starts on the
      // default renderer (main.cpp) instead of losing the device again.
      std::ofstream(shader_cache_dir() / "startup.pending", std::ios::binary) << 2;
      host::log("vulkan: the GPU was lost; the next start uses the default renderer (pick Vulkan in the settings to try it again)");
    }
    check(submitted, "submit");
    PresentPacer* pacer = paced ? present_pacer() : nullptr;
    if (pacer) {
      // CRT mode: the frame finished on the GPU, then frame delay holds it until the beam is in the
      // hidden window (or not, when it is late), then it flips at once (IMMEDIATE), as on Direct3D 11.
      while (vkGetFenceStatus(device_, f.fence) == VK_NOT_READY) YieldProcessor();
      if (tapped_) pacer->frame_pixels(readback_.mapped, (int)tap_w_, (int)tap_h_, size_t(tap_w_) * 4);
      pacer->frame_ready();
    }
    if (presented && acquired_) {
      const double present_call = host::now_seconds();
      VkPresentInfoKHR p{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
      p.waitSemaphoreCount = 1; p.pWaitSemaphores = &swap_done_[image_index_];
      p.swapchainCount = 1; p.pSwapchains = &swapchain_; p.pImageIndices = &image_index_;
      VkPresentIdKHR present_id{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
      if (reflex_present) {
        present_id.swapchainCount = 1; present_id.pPresentIds = &reflex_frame_id_; p.pNext = &present_id;
        reflex_last_present_ = reflex_frame_id_;   // ids must rise: a second picture in one game frame goes without
        reflex_marker(VK_LATENCY_MARKER_PRESENT_START_NV, reflex_frame_id_);
      }
      host::input_timing::present_begin(host::now_seconds());
      const VkResult r = [&] { host::perf::Scope wait_cost(host::perf::Stage::Wait); return vkQueuePresentKHR(queue_, &p); }();
      host::input_timing::present_end(host::now_seconds());
      if (reflex_present) reflex_marker(VK_LATENCY_MARKER_PRESENT_END_NV, reflex_frame_id_);
      stat_acquire_ += acquire_wait_; stat_present_ += host::now_seconds() - present_call; ++stat_frames_;
      if (pacer) { pacer->presented(); pacer = nullptr; }
      if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR || exclusive_lost(r)) swapchain_dirty_ = true;
      else if (r != VK_SUCCESS) check(r, "present");
      ++presented_;
    }
    if (pacer) pacer->presented();   // the MiSTer's picture went out with no window present (minimized)
    acquired_ = false;
    tapped_ = false;
    // The beam simulator: its thread shows the picture once the GPU has finished it (a fence of the picture's own,
    // after everything sent so far). Nothing is waited for here.
    if (beam_into_ >= 0) {
      VkFence& ready = beam_ready_[beam_into_];
      vkWaitForFences(device_, 1, &ready, VK_TRUE, UINT64_MAX);   // of a picture that was never shown: long done
      vkResetFences(device_, 1, &ready);
      { std::lock_guard<std::recursive_mutex> queue_lock(queue_mutex_); check(vkQueueSubmit(queue_, 0, nullptr, ready), "submit beam picture"); }
      beam_presenter_.publish(beam_into_);
      beam_into_ = -1;
      ++presented_;
    }
  }

  void begin_efb(bool clear_all = false) {
    if (rendering_) return;
    Frame_& f = frames_[slot_];
    barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    barrier(f.cmd, efb_depth_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    if (render_passes_) {
      VkClearValue clears[2]{};
      clears[0].color = {{0, 0, 0, 1}}; clears[1].depthStencil = {0.0f, 0};
      begin_pass(f.cmd, clear_all ? efb_pass_clear_ : efb_pass_load_, efb_framebuffer_, {width_, height_}, clears, 2);
      rendering_ = true;
      bound_pipeline_ = VK_NULL_HANDLE;
      return;
    }
    const bool msaa = samples_ != VK_SAMPLE_COUNT_1_BIT;
    if (msaa) {
      barrier(f.cmd, msaa_color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      barrier(f.cmd, msaa_depth_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = msaa ? msaa_color_.view : efb_color_.view; color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = clear_all ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD; color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{0, 0, 0, 1}};
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView = msaa ? msaa_depth_.view : efb_depth_.view; depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp = color.loadOp; depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE; depth.clearValue.depthStencil = {0.0f, 0};
    if (msaa) {
      color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT; color.resolveImageView = efb_color_.view;
      color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      depth.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT; depth.resolveImageView = efb_depth_.view;
      depth.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, {width_, height_}}; info.layerCount = 1;
    info.colorAttachmentCount = 1; info.pColorAttachments = &color; info.pDepthAttachment = &depth;
    vkCmdBeginRendering(f.cmd, &info);
    rendering_ = true;
    bound_pipeline_ = VK_NULL_HANDLE;
  }
  void end_efb() {
    if (!rendering_) return;
    if (render_passes_) vkCmdEndRenderPass(frames_[slot_].cmd);
    else vkCmdEndRendering(frames_[slot_].cmd);
    rendering_ = false;
  }

  // ---- Render passes: the path for drivers without dynamic rendering ----
  // Every pass keeps its images in the layouts the barriers around it put them in (no transitions of
  // its own); those barriers wait on everything before, as for dynamic rendering.
  VkRenderPass make_efb_pass(VkAttachmentLoadOp load) {
    VkAttachmentDescription a[2]{};
    a[0].format = VK_FORMAT_R8G8B8A8_UNORM; a[0].samples = VK_SAMPLE_COUNT_1_BIT;
    a[0].loadOp = load; a[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a[0].initialLayout = a[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    a[1] = a[0];
    a[1].format = VK_FORMAT_D32_SFLOAT;
    a[1].initialLayout = a[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1; sub.pColorAttachments = &color; sub.pDepthStencilAttachment = &depth;
    return make_pass(a, 2, sub);
  }
  VkRenderPass make_color_pass(VkFormat format, VkAttachmentLoadOp load) {
    VkAttachmentDescription a{};
    a.format = format; a.samples = VK_SAMPLE_COUNT_1_BIT; a.loadOp = load; a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = a.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1; sub.pColorAttachments = &color;
    return make_pass(&a, 1, sub);
  }
  VkRenderPass make_pass(const VkAttachmentDescription* a, uint32_t n, const VkSubpassDescription& sub) {
    // Outside work first: the same dependency the barriers give, stated for the pass as well.
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL; dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; dep.dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dep.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; dep.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount = n; info.pAttachments = a; info.subpassCount = 1; info.pSubpasses = &sub;
    info.dependencyCount = 1; info.pDependencies = &dep;
    VkRenderPass p; check(vkCreateRenderPass(device_, &info, nullptr, &p), "render pass");
    return p;
  }
  VkFramebuffer make_framebuffer(VkRenderPass pass, const VkImageView* views, uint32_t n, uint32_t w, uint32_t h) {
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = pass; info.attachmentCount = n; info.pAttachments = views; info.width = w; info.height = h; info.layers = 1;
    VkFramebuffer fb; check(vkCreateFramebuffer(device_, &info, nullptr, &fb), "framebuffer");
    return fb;
  }
  static void begin_pass(VkCommandBuffer cmd, VkRenderPass pass, VkFramebuffer fb, VkExtent2D extent, const VkClearValue* clears, uint32_t n) {
    VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    info.renderPass = pass; info.framebuffer = fb; info.renderArea = {{0, 0}, extent};
    info.clearValueCount = n; info.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &info, VK_SUBPASS_CONTENTS_INLINE);
  }

  void rebuild_efb() {
    idle();
    host::log("vulkan: internal scale %d -> %d", scale_, pick_scale());
    end_efb();
    retire(efb_color_); retire(efb_depth_); retire(msaa_color_); retire(msaa_depth_);
    for (auto& c : copies_) retire(c.second);
    copies_.clear();
    copy_guards_.clear();
    scale_ = pick_scale();
    create_efb();
    Frame_& f = frames_[slot_];
    begin_efb(true);
    (void)f;
    efb_cleared_ = true;
  }

  void drop_textures() {
    for (auto& t : textures_) retire(t.second);
    textures_.clear();
  }

  // ---- Shaders and pipelines ----
  VkShaderModule module(const std::vector<uint32_t>& words) {
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = words.size() * 4; info.pCode = words.data();
    VkShaderModule m; check(vkCreateShaderModule(device_, &info, nullptr, &m), "shader module");
    return m;
  }
  VkShaderModule cached_module(uint64_t key, const std::string& hlsl, bool vertex) {
    const uint64_t k = key ^ (vertex ? 0xA5A5000000000000ull : 0x5A5A000000000000ull);
    if (auto i = modules_.find(k); i != modules_.end()) return i->second;
    VkShaderModule m = module(spirv_for(hlsl, vertex));
    modules_.emplace(k, m);
    return m;
  }

  VkPipeline blit_pipeline(VkFormat format) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, blit_vs_, "main", nullptr};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, blit_ps_, "main", nullptr};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState blend{}; blend.colorWriteMask = 0xF;
    return build_pipeline(stages, vi, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, blend,
                          false, false, VK_COMPARE_OP_ALWAYS, blit_layout_, format, VK_FORMAT_UNDEFINED);
  }

  VkPipeline build_pipeline(const VkPipelineShaderStageCreateInfo* stages, const VkPipelineVertexInputStateCreateInfo& vi,
                            VkPrimitiveTopology topology, VkPolygonMode fill, VkCullModeFlags cull,
                            const VkPipelineColorBlendAttachmentState& blend, bool depth_test, bool depth_write, VkCompareOp compare,
                            VkPipelineLayout layout, VkFormat color, VkFormat depth,
                            VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT,
                            bool upscale_outputs = false, VkColorComponentFlags mvec_write = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT,
                            VkColorComponentFlags hud_write = VK_COLOR_COMPONENT_R_BIT) {
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = topology;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1; vp.scissorCount = 1;
    // Dynamic, so these are never used; given anyway, as Dawn does, for drivers that read them.
    static const VkViewport unused_viewport{0, 0, 640, 480, 0, 1};
    static const VkRect2D unused_scissor{{0, 0}, {640, 480}};
    vp.pViewports = &unused_viewport; vp.pScissors = &unused_scissor;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = fill; rs.cullMode = cull; rs.frontFace = VK_FRONT_FACE_CLOCKWISE; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = samples;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = depth_test; ds.depthWriteEnable = depth_write; ds.depthCompareOp = compare;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    // With the upscaler's outputs: motion vectors (attachment 1) and the HUD mask (2), never blended.
    VkPipelineColorBlendAttachmentState blends[3] = {blend, {}, {}};
    blends[1].colorWriteMask = mvec_write; blends[2].colorWriteMask = hud_write;
    const VkFormat formats[3] = {color, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R8_UNORM};
    const uint32_t outputs = upscale_outputs ? 3 : 1;
    cb.attachmentCount = outputs; cb.pAttachments = blends;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2; dy.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = outputs; rendering.pColorAttachmentFormats = formats; rendering.depthAttachmentFormat = depth;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    if (render_passes_) {
      // A pipeline is built for a render pass of the same formats: the EFB's (with depth), an EFB
      // copy's (RGBA8) or the window's (a swapchain of RGBA8 takes either, being compatible).
      if (depth == VK_FORMAT_UNDEFINED && color != VK_FORMAT_R8G8B8A8_UNORM && !present_pass_)
        present_pass_ = make_color_pass(color, VK_ATTACHMENT_LOAD_OP_CLEAR);   // no swapchain yet (minimized at start)
      info.renderPass = depth != VK_FORMAT_UNDEFINED ? efb_pass_load_ : color == VK_FORMAT_R8G8B8A8_UNORM ? copy_pass_ : present_pass_;
      if (upscale_outputs) throw std::runtime_error("vulkan: the upscaler's outputs need Vulkan 1.3");
    } else info.pNext = &rendering;
    info.stageCount = 2; info.pStages = stages; info.pVertexInputState = &vi;
    info.pInputAssemblyState = &ia; info.pViewportState = &vp; info.pRasterizationState = &rs; info.pMultisampleState = &ms;
    info.pDepthStencilState = &ds; info.pColorBlendState = &cb; info.pDynamicState = &dy; info.layout = layout;
    VkPipeline p; check(vkCreateGraphicsPipelines(device_, pipeline_cache_, 1, &info, nullptr, &p), "pipeline");
    return p;
  }

  // The GX blend, depth and cull state of a draw, packed into the pipeline key.
  static uint32_t pipeline_state(const DrawCall& dc, DrawTopology topology) {
    const uint32_t blend = dc.bp.blendmode(), zmode = dc.bp.zmode(), cull = dc.bp.cullmode();
    uint32_t sf = bits(blend, 8, 3), df = bits(blend, 5, 3);
    if ((dc.bp.zcontrol() & 7) != 1) {   // no destination alpha in this EFB format: it reads as 1
      if (sf == 6) sf = 1; if (sf == 7) sf = 0; if (df == 6) df = 1; if (df == 7) df = 0;
    }
    uint32_t s = 0;
    s |= (blend & 1);                       // 0: blending on
    s |= sf << 1;                           // 1..3
    s |= df << 4;                           // 4..6
    s |= ((blend >> 11) & 1) << 7;          // 7: reverse subtract
    s |= ((blend >> 3) & 1) << 8;           // 8: colour write
    s |= ((blend >> 4) & 1) << 9;           // 9: alpha write
    s |= (zmode & 1) << 10;                 // 10: depth test
    s |= (((zmode & 1) && (zmode & 16)) ? 1u : 0u) << 11;   // 11: depth write
    s |= bits(zmode, 1, 3) << 12;           // 12..14: compare
    s |= (cull & 3) << 15;                  // 15..16
    s |= (topology == DrawTopology::Lines ? 1u : 0u) << 17;
    return s;
  }

  VkPipeline pipeline(const DrawCall& dc, DrawTopology topology) {
    uber_draw_ = false;
    auto vs = make_vs_uid(dc); auto ps = make_ps_uid(dc);
    // Bits 19 and up: the EFB's sample count, so an MSAA change builds its own pipelines.
    const PipelineKey key{vs.hash(), ps.hash(), pipeline_state(dc, topology) | (uint32_t(samples_) << 19)};
    if (opts_.shader_mode == 1 && !(dc.bp.ztex2() & 12)) {   // Ubershaders: every draw but z-texture ones
      note_state_recipe(key, dc, topology);   // kept for the other modes
      if (VkPipeline u = uber_pipeline_now(key.state, vs, ps)) return u;
    }
    if (auto i = pipelines_.find(key); i != pipelines_.end()) return i->second;
    note_state_recipe(key, dc, topology);
    const std::string vs_hlsl = generate_vertex_shader(vs), ps_hlsl = generate_pixel_shader(ps);
    // A pipeline not built yet goes to the worker and this draw is skipped until it is there (a frame
    // or two), as Dolphin's "skip drawing" does: compiling it here held the whole frame, a hitch at
    // every new scene, effect and stage piece in a first session. A frame that copies the picture
    // into a texture outside a match (a portrait, a stage screen) and a depth-texture draw still wait
    // for theirs, since what they draw lasts in that texture for the whole scene.
    if (async_pipelines_ && !exact_frame_ && !(dc.bp.ztex2() & 12) && !worker_failed_.count(key)) {
      if (pending_pipelines_.insert(key).second) {
        std::lock_guard<std::mutex> lock(jobs_mutex_);
        jobs_.push_back({key, vs_hlsl, ps_hlsl});
        jobs_cv_.notify_one();
      }
      // Meanwhile the ubershaders draw it, exactly as its own shaders will (gx_ubershader.h;
      // tests/ubershader/), if their pipeline for this blend, depth and cull state is built.
      return opts_.shader_mode == 2 ? uber_pipeline(key.state, vs, ps) : VK_NULL_HANDLE;
    }
    VkPipeline p = game_pipeline(key, cached_module(key.vs, vs_hlsl, true), cached_module(key.ps, ps_hlsl, false));
    if (recipes_.size() < kMaxRecipes) recipes_.push_back({key.vs, key.ps, spirv_hash(vs_hlsl, true), spirv_hash(ps_hlsl, false), key.state});
    return p;
  }

  // Pipelines of earlier sessions, built before the first frame. A pipeline first needed mid-match
  // compiled on the render thread and held that frame (a stutter at each new effect or stage piece),
  // as on Direct3D 12 before its own prewarm. Each one the game builds is recorded with the SPIR-V
  // files of its two shaders; at the next start those are read back and built through the pipeline
  // cache. A recipe whose SPIR-V is gone (a cleared cache) is dropped.
  using Recipe = vk_recipes::Recipe;   // the file format (vulkan_recipes.h, unit-tested)
  static constexpr size_t kMaxRecipes = vk_recipes::kMax;
  std::vector<Recipe> recipes_;

  void prewarm_pipelines() {
    // The player's own recipes (and a vk_recipes.shipped.bin, if one is ever put here; none is made: these
    // name SPIR-V files, so they only fit the build that wrote them). What a release ships is GX state,
    // which fits every build: prewarm_from_state, below.
    // A build with another shader generator or another gx_vulkan.cpp would build these keys from the old
    // build's SPIR-V or state packing (a wrong picture after an update): their file is dropped, and the
    // pipelines come back from the GX-state recipes (prewarm_from_state), mostly from SPIR-V still cached.
    // generator.txt names the build the recipes are for; a cache from before it had none.
    {
      const std::filesystem::path stamp = shader_cache_dir() / "generator.txt";
      std::string had;
      { std::ifstream f(stamp); std::getline(f, had); }
      if (had != GX_VULKAN_CACHE_VERSION) {
        std::error_code ec;
        const bool dropped = std::filesystem::remove(shader_cache_dir() / "vk_recipes.bin", ec);
        std::filesystem::remove(shader_cache_dir() / "vk_recipes.shipped.bin", ec);
        std::ofstream(stamp, std::ios::trunc) << GX_VULKAN_CACHE_VERSION << "\n";
        if (dropped) host::log("vulkan: the pipeline recipes are from another build's shaders; rebuilding them from the GX-state recipes");
      }
    }
    const std::vector<Recipe> saved = vk_recipes::merge({shader_cache_dir() / "vk_recipes.bin", shader_cache_dir() / "vk_recipes.shipped.bin"});
    if (saved.empty()) { prewarm_from_state(); return; }
    const auto start = std::chrono::steady_clock::now();
    size_t built = 0;
    for (const Recipe& r : saved) {
      const PipelineKey key{r.vs, r.ps, r.state};
      // Another MSAA sample count than this session's draws to other images: kept for when it is used.
      if (state_samples(r.state) != samples_) { recipes_.push_back(r); continue; }
      if (pipelines_.count(key)) continue;
      if ((r.state >> 18) & 1) continue;   // a wireframe recipe from an earlier build
      // Ubershaders mode: none of the draws' own pipelines (the z-texture ones come back from the GX-state
      // recipes below); kept in the list, so the recipes are still saved for the other modes.
      if (opts_.shader_mode == 1 && r.vs != kUberVS) { recipes_.push_back(r); continue; }
      if (opts_.shader_mode == 0 && r.vs == kUberVS) { recipes_.push_back(r); continue; }
      const uint64_t vk = key.vs ^ 0xA5A5000000000000ull, pk = key.ps ^ 0x5A5A000000000000ull;
      VkShaderModule vm = VK_NULL_HANDLE, pm = VK_NULL_HANDLE;
      if (auto i = modules_.find(vk); i != modules_.end()) vm = i->second;
      else if (auto w = read_spirv(spirv_path(r.vs_spv, true)); !w.empty()) { vm = module(w); modules_.emplace(vk, vm); }
      if (auto i = modules_.find(pk); i != modules_.end()) pm = i->second;
      else if (auto w = read_spirv(spirv_path(r.ps_spv, false)); !w.empty()) { pm = module(w); modules_.emplace(pk, pm); }
      if (!vm || !pm) continue;
      game_pipeline(key, vm, pm);
      recipes_.push_back(r);
      ++built;
    }
    host::log("vulkan: prewarmed %zu pipelines from %zu recipes in %.1f ms", built, saved.size(),
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    prewarm_from_state();
  }

  // Recipes as GX state (gx_state_recipes.h): any build can use them, since the shaders are generated
  // from them. Read from every cache folder (Direct3D's, this one's) and the release's shipped/
  // (tools/ship_pipeline_recipes.py). A pipeline not built by now is generated, compiled (its SPIR-V
  // cached) and built here, before the first frame: the first start of a release compiles the shipped
  // ones once, with the progress panel, instead of hitching mid-match; it then joins vk_recipes.bin.
  // This renderer's own requests are kept in vulkan-v1/recipes.bin for the next release to ship.
  using StateRecipe = state_recipes::Recipe;
  std::vector<StateRecipe> state_recipes_;   // render thread only; this cache folder's recipes.bin
  std::unordered_set<PipelineKey, PipelineKeyHash> state_keys_;
  static bool state_draw(const StateRecipe& r, DrawCall& dc, DrawTopology& topology) {
    if ((r.topology != state_recipes::kTriangles && r.topology != state_recipes::kLines) || (r.xf[0x3F] & 15) > 8 || (r.xf[9] & 3) > 2) return false;
    dc.components = r.components; dc.bp = r.bp;
    std::memcpy(dc.xf_regs, r.xf, sizeof(r.xf));
    topology = r.topology == state_recipes::kLines ? DrawTopology::Lines : DrawTopology::Triangles;
    return true;
  }
  PipelineKey state_key(const DrawCall& dc, DrawTopology topology) const {
    return PipelineKey{make_vs_uid(dc).hash(), make_ps_uid(dc).hash(), pipeline_state(dc, topology) | (uint32_t(samples_) << 19)};
  }
  void note_state_recipe(const PipelineKey& key, const DrawCall& dc, DrawTopology topology) {
    if (state_recipes_.size() >= state_recipes::kMax || !state_keys_.insert(key).second) return;
    StateRecipe r{};
    r.topology = topology == DrawTopology::Lines ? state_recipes::kLines : state_recipes::kTriangles;
    r.components = dc.components; r.bp = dc.bp;
    std::memcpy(r.xf, dc.xf_regs, sizeof(r.xf));
    state_recipes_.push_back(r);
  }
  void prewarm_from_state() {
    const auto start = std::chrono::steady_clock::now();
    const std::filesystem::path own = shader_cache_dir() / "recipes.bin";
    std::vector<StateRecipe> mine;
    state_recipes::read(own, mine);
    for (const StateRecipe& r : mine) {
      DrawCall dc{}; DrawTopology topology;
      if (state_draw(r, dc, topology) && state_keys_.insert(state_key(dc, topology)).second) state_recipes_.push_back(r);
    }
    const std::vector<StateRecipe> all = state_recipes::read_all(shader_cache_dir().parent_path());
    std::vector<std::pair<DrawCall, DrawTopology>> todo;
    std::unordered_set<PipelineKey, PipelineKeyHash> queued;
    for (const StateRecipe& r : all) {
      DrawCall dc{}; DrawTopology topology;
      if (!state_draw(r, dc, topology)) continue;
      const PipelineKey key = state_key(dc, topology);
      if (opts_.shader_mode == 1 && !(dc.bp.ztex2() & 12)) { uber_states_.insert(key.state); continue; }
      if (!pipelines_.count(key) && queued.insert(key).second) todo.emplace_back(dc, topology);
    }
    size_t built = 0, failed = 0;
    bool panel = false;
    const double panel_after = host::now_seconds() + 0.4;   // a warm cache never flashes it
    for (size_t i = 0; i < todo.size(); ++i) {
      const DrawCall& dc = todo[i].first;
      const auto vs = make_vs_uid(dc); const auto ps = make_ps_uid(dc);
      const PipelineKey key{vs.hash(), ps.hash(), pipeline_state(dc, todo[i].second) | (uint32_t(samples_) << 19)};
      try {
        const std::string vs_hlsl = generate_vertex_shader(vs), ps_hlsl = generate_pixel_shader(ps);
        VkShaderModule vm = cached_module(key.vs, vs_hlsl, true), pm = cached_module(key.ps, ps_hlsl, false);
        if (!vm || !pm) { ++failed; continue; }
        game_pipeline(key, vm, pm);
        if (recipes_.size() < kMaxRecipes) recipes_.push_back({key.vs, key.ps, spirv_hash(vs_hlsl, true), spirv_hash(ps_hlsl, false), key.state});
        ++built;
      } catch (const std::exception& e) {
        ++failed;
        host::log("vulkan: a recipe's pipeline was not built: %s", e.what());
      }
      if (host::now_seconds() >= panel_after) {
        host::loading_show(L"Compiling shaders (first launch of this version)", i + 1, todo.size());
        panel = true;
      }
    }
    if (opts_.shader_mode == 1) {   // Ubershaders mode: their pipeline for every known state, before the first frame
      for (const Recipe& r : recipes_) if (state_samples(r.state) == samples_ && !((r.state >> 18) & 1)) uber_states_.insert(r.state);
      size_t n = 0;
      for (uint32_t s : uber_states_) {
        try { build_uber_pipeline(s); } catch (const std::exception& e) { host::log("vulkan: an ubershader pipeline was not built: %s", e.what()); }
        if (host::now_seconds() >= panel_after) { host::loading_show(L"Building the ubershaders' pipelines", ++n, uber_states_.size()); panel = true; }
      }
      host::log("vulkan: Ubershaders mode: %zu blend/depth/cull states ready", uber_states_.size());
    }
    if (panel) host::loading_close();
    host::log("vulkan: %zu GX-state recipes (every cache folder and the release's shipped ones): built %zu pipelines, %zu failed, in %.1f ms",
              all.size(), built, failed, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }

  void save_pipeline_recipes() {
    if (!state_recipes_.empty() && !state_recipes::write(shader_cache_dir() / "recipes.bin", state_recipes_))
      host::log("vulkan: the GX-state recipes could not be saved");
    if (recipes_.empty()) return;
    if (!vk_recipes::write(shader_cache_dir() / "vk_recipes.bin", recipes_)) host::log("vulkan: the pipeline recipes could not be saved");
  }

  // ---- The pipeline worker ----
  // One thread builds the pipelines draws ask for (compile, shader modules, pipeline) and hands them
  // back; the render thread files them at the start of a frame (integrate_pipelines), so only it ever
  // touches the maps. MELEE_VULKAN_SYNC_PIPELINES=1 (tests): every pipeline built on the render thread.
  struct PipelineJob { PipelineKey key; std::string vs_hlsl, ps_hlsl; };
  struct PipelineDone {
    PipelineKey key{};
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkShaderModule vs = VK_NULL_HANDLE, ps = VK_NULL_HANDLE;
    uint64_t vs_spv = 0, ps_spv = 0;
  };
  std::mutex jobs_mutex_;
  std::condition_variable jobs_cv_;
  std::deque<PipelineJob> jobs_;
  std::deque<PipelineJob> low_jobs_;   // the ubershaders' pipelines, built when nothing else waits
  std::vector<PipelineDone> done_;
  bool worker_stop_ = false;
  std::thread worker_;
  std::unordered_set<PipelineKey, PipelineKeyHash> pending_pipelines_, worker_failed_;   // render thread only
  bool async_pipelines_ = false, exact_frame_ = false;

  // ---- Ubershaders (gx_ubershader.h) ----
  // A draw whose pipeline is still compiling on the worker is drawn with the ubershaders' pipeline for
  // its blend, depth and cull state (Dolphin's Hybrid Ubershaders) instead of being skipped; they give
  // the same pixels (tests/ubershader/ checks every recipe). Their pipelines are keyed like the others
  // with two fixed shader keys, so they are saved in vk_recipes.bin and built before the first frame
  // next time; a state not built yet is queued on the worker behind everything a draw waits for, and
  // the draw is skipped as before until it is there. Draws whose depth comes from a texture, and frames
  // that wait for their pipelines (exact_frame_), never get here.
  static constexpr uint64_t kUberVS = 0x55424552564B5653ull, kUberPS = 0x55424552564B5053ull;   // "UBERVKVS", "UBERVKPS"
  bool uber_draw_ = false;           // render thread: the last pipeline() was an uber one
  UberConstants uber_constants_{};   // its constants
  uint64_t uber_draws_ = 0, uber_logged_ = 0;
  std::unordered_set<uint32_t> uber_states_;   // Ubershaders mode's prewarm
  // Ubershaders mode: built here when a state is new (once per state; the driver's pipeline build).
  VkPipeline build_uber_pipeline(uint32_t state) {
    const PipelineKey key{kUberVS, kUberPS, state};
    if (auto i = pipelines_.find(key); i != pipelines_.end()) return i->second;
    const std::string vs_hlsl = uber_vertex_shader(), ps_hlsl = uber_pixel_shader(false);
    VkPipeline p = game_pipeline(key, cached_module(kUberVS, vs_hlsl, true), cached_module(kUberPS, ps_hlsl, false));
    if (recipes_.size() < kMaxRecipes) recipes_.push_back({kUberVS, kUberPS, spirv_hash(vs_hlsl, true), spirv_hash(ps_hlsl, false), state});
    return p;
  }
  VkPipeline uber_pipeline_now(uint32_t state, const VSUid& vs, const PSUid& ps) {
    VkPipeline p = VK_NULL_HANDLE;
    try { p = build_uber_pipeline(state); } catch (const std::exception& e) { if (++pipeline_failures_ <= 5) host::log("%s", e.what()); }
    if (!p) return VK_NULL_HANDLE;   // the draw's own pipeline instead
    fill_uber_constants(vs, ps, uber_constants_);
    uber_draw_ = true;
    return p;
  }
  void queue_uber_job(const PipelineKey& key) {   // jobs_mutex_ held or the worker not started
    if (!pending_pipelines_.insert(key).second) return;
    low_jobs_.push_back({key, uber_vertex_shader(), uber_pixel_shader(false)});
  }
  void queue_uber_pipelines() {
    if (opts_.shader_mode != 2) return;   // Hybrid only (Ubershaders mode built them in the prewarm)
    std::unordered_set<uint32_t> states;
    for (const Recipe& r : recipes_) if (r.vs != kUberVS && state_samples(r.state) == samples_ && !((r.state >> 18) & 1)) states.insert(r.state);
    size_t queued = 0;
    for (uint32_t s : states) {
      const PipelineKey key{kUberVS, kUberPS, s};
      if (pipelines_.count(key)) continue;
      queue_uber_job(key);
      ++queued;
    }
    host::log("vulkan: ubershaders: %zu blend/depth/cull states known, %zu of their pipelines to build on the worker", states.size(), queued);
  }
  VkPipeline uber_pipeline(uint32_t state, const VSUid& vs, const PSUid& ps) {
    const PipelineKey key{kUberVS, kUberPS, state};
    if (auto i = pipelines_.find(key); i != pipelines_.end()) {
      fill_uber_constants(vs, ps, uber_constants_);
      uber_draw_ = true;
      ++uber_draws_;
      return i->second;
    }
    if (!worker_failed_.count(key)) {
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      queue_uber_job(key);
      jobs_cv_.notify_one();
    }
    return VK_NULL_HANDLE;
  }

  void start_pipeline_worker() {
    const char* sync = std::getenv("MELEE_VULKAN_SYNC_PIPELINES");
    if (sync && *sync == '1') return;
    seen_recipes_ = saved_recipes_ = recipes_.size();   // what the prewarm read back is on disk already
    queue_uber_pipelines();
    worker_ = std::thread([this] { pipeline_worker(); });
    async_pipelines_ = true;
  }
  void stop_pipeline_worker() {
    if (!worker_.joinable()) return;
    {
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      worker_stop_ = true;
      jobs_.clear();
      low_jobs_.clear();
    }
    jobs_cv_.notify_all();
    worker_.join();
    async_pipelines_ = false;
    integrate_pipelines();
  }
  void pipeline_worker() {
    for (;;) {
      PipelineJob job;
      std::vector<Recipe> save;
      std::vector<StateRecipe> save_state;
      bool saving = false;
      {
        std::unique_lock<std::mutex> lock(jobs_mutex_);
        jobs_cv_.wait(lock, [this] { return worker_stop_ || !jobs_.empty() || save_ready_ || !low_jobs_.empty(); });
        if (worker_stop_) return;
        // Pipelines a draw waits for first, then the caches' save, then the ubershaders' pipelines.
        if (!jobs_.empty()) { job = std::move(jobs_.front()); jobs_.pop_front(); }
        else if (save_ready_) { save.swap(save_recipes_); save_state.swap(save_state_); save_ready_ = false; saving = true; }
        else { job = std::move(low_jobs_.front()); low_jobs_.pop_front(); }
      }
      if (saving) { if (!save.empty()) write_caches(save, save_state); continue; }
      PipelineDone d;
      d.key = job.key;
      try {
        d.vs = module(spirv_for(job.vs_hlsl, true));
        d.ps = module(spirv_for(job.ps_hlsl, false));
        d.pipeline = make_game_pipeline(job.key, d.vs, d.ps);
        d.vs_spv = spirv_hash(job.vs_hlsl, true);
        d.ps_spv = spirv_hash(job.ps_hlsl, false);
      } catch (const std::exception& e) {
        host::log("vulkan: pipeline worker: %s", e.what());
      }
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      done_.push_back(d);
    }
  }
  // The pipelines learned so far go to disk during the session, not only when the program closes:
  // a crash, a forced close or a power cut used to lose every one of them, so the next start built
  // them again inside frames (menus) or skipped draws for them (matches). Saved once no new pipeline
  // has come for kSaveQuiet, so a burst (a new scene, a new stage) is written once at its end; the
  // writing is the worker's (never the frame's), after any pipeline a draw is waiting for.
  static constexpr auto kSaveQuiet = std::chrono::seconds(3);
  std::vector<Recipe> save_recipes_;   // jobs_mutex_
  std::vector<StateRecipe> save_state_;   // jobs_mutex_
  bool save_ready_ = false;            // jobs_mutex_
  size_t seen_recipes_ = 0, saved_recipes_ = 0;               // render thread only
  std::chrono::steady_clock::time_point last_new_recipe_{};   // render thread only
  void maybe_save_caches() {
    const auto now = std::chrono::steady_clock::now();
    if (recipes_.size() != seen_recipes_) { seen_recipes_ = recipes_.size(); last_new_recipe_ = now; return; }
    if (seen_recipes_ == saved_recipes_ || now - last_new_recipe_ < kSaveQuiet) return;
    std::vector<Recipe> copy = recipes_;
    std::vector<StateRecipe> state = state_recipes_;
    {
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      save_recipes_.swap(copy);
      save_state_.swap(state);
      save_ready_ = true;
    }
    jobs_cv_.notify_one();
    saved_recipes_ = seen_recipes_;
  }
  // Each file is written beside itself and then put in place, so a crash mid-write leaves the old one.
  void write_caches(const std::vector<Recipe>& recipes, const std::vector<StateRecipe>& state) {
    const auto start = std::chrono::steady_clock::now();
    const std::filesystem::path dir = shader_cache_dir();
    std::error_code ec;
    if (!state.empty()) state_recipes::write(dir / "recipes.bin", state);
    if (vk_recipes::write(dir / "vk_recipes.bin.new", recipes)) std::filesystem::rename(dir / "vk_recipes.bin.new", dir / "vk_recipes.bin", ec);
    size_t size = 0;
    // The driver's own cache: pipelines are made through it on this thread and the render thread
    // at once already, and reading its data needs no outside lock (unlike merging into it).
    if (pipeline_cache_ && vkGetPipelineCacheData(device_, pipeline_cache_, &size, nullptr) == VK_SUCCESS && size) {
      std::string data(size, '\0');
      if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, data.data()) == VK_SUCCESS) {
        bool ok;
        {
          std::ofstream f(dir / "pipelines.bin.new", std::ios::binary | std::ios::trunc);
          f.write(data.data(), (std::streamsize)size);
          ok = (bool)f;
        }
        if (ok) std::filesystem::rename(dir / "pipelines.bin.new", dir / "pipelines.bin", ec);
      }
    }
    host::log("vulkan: saved %zu pipeline recipes and %zu KB of the driver's cache in %.1f ms (pipeline worker)", recipes.size(),
              size / 1024, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }

  void integrate_pipelines() {
    std::vector<PipelineDone> done;
    {
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      done.swap(done_);
    }
    for (const PipelineDone& d : done) {
      pending_pipelines_.erase(d.key);
      // A module already kept (the same shader in another pipeline) stays; the new copy goes, which
      // is allowed once a pipeline is built from it.
      const uint64_t vk = d.key.vs ^ 0xA5A5000000000000ull, pk = d.key.ps ^ 0x5A5A000000000000ull;
      if (d.vs && !modules_.emplace(vk, d.vs).second) vkDestroyShaderModule(device_, d.vs, nullptr);
      if (d.ps && !modules_.emplace(pk, d.ps).second) vkDestroyShaderModule(device_, d.ps, nullptr);
      if (!d.pipeline) { worker_failed_.insert(d.key); continue; }   // the next draw builds it here and says why
      if (!pipelines_.emplace(d.key, d.pipeline).second) { vkDestroyPipeline(device_, d.pipeline, nullptr); continue; }
      if (recipes_.size() < kMaxRecipes) recipes_.push_back({d.key.vs, d.key.ps, d.vs_spv, d.ps_spv, d.key.state, 0});
    }
  }

  VkPipeline game_pipeline(const PipelineKey& key, VkShaderModule vs_module, VkShaderModule ps_module) {
    VkPipeline p = make_game_pipeline(key, vs_module, ps_module);
    pipelines_.emplace(key, p);
    return p;
  }

  // The pipeline itself, kept nowhere: the pipeline worker builds through this too, so it reads only
  // what never changes after start (the layout) and the key (its sample count is the key's bits 19 up).
  VkPipeline make_game_pipeline(const PipelineKey& key, VkShaderModule vs_module, VkShaderModule ps_module) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs_module, "main", nullptr};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, ps_module, "main", nullptr};
    // gx::Vertex in declaration order of the generated vertex shader's inputs (locations 0..14).
    VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    std::vector<VkVertexInputAttributeDescription> attrs;
    attrs.push_back({0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0});
    attrs.push_back({1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12});
    attrs.push_back({2, 0, VK_FORMAT_R8G8B8A8_UNORM, 24});
    attrs.push_back({3, 0, VK_FORMAT_R8G8B8A8_UNORM, 28});
    for (uint32_t i = 0; i < 8; ++i) attrs.push_back({4 + i, 0, VK_FORMAT_R32G32_SFLOAT, 32 + 8 * i});
    attrs.push_back({12, 0, VK_FORMAT_R8G8B8A8_UINT, 96});
    attrs.push_back({13, 0, VK_FORMAT_R8G8B8A8_UINT, 100});
    attrs.push_back({14, 0, VK_FORMAT_R8G8B8A8_UINT, 104});   // texmtx[7], then pad[0]: a point's corner
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &binding;
    vi.vertexAttributeDescriptionCount = (uint32_t)attrs.size(); vi.pVertexAttributeDescriptions = attrs.data();
    static const VkBlendFactor src[] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
                                        VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA};
    static const VkBlendFactor dst[] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
                                        VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA};
    static const VkCompareOp compare[] = {VK_COMPARE_OP_NEVER, VK_COMPARE_OP_GREATER, VK_COMPARE_OP_EQUAL, VK_COMPARE_OP_GREATER_OR_EQUAL,
                                          VK_COMPARE_OP_LESS, VK_COMPARE_OP_NOT_EQUAL, VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_ALWAYS};
    const uint32_t s = key.state;
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = s & 1;
    blend.srcColorBlendFactor = src[bits(s, 1, 3)]; blend.dstColorBlendFactor = dst[bits(s, 4, 3)];
    blend.colorBlendOp = bits(s, 7, 1) ? VK_BLEND_OP_REVERSE_SUBTRACT : VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = (bits(s, 8, 1) ? (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT) : 0) |
                           (bits(s, 9, 1) ? VK_COLOR_COMPONENT_A_BIT : 0);
    static const VkCullModeFlags culls[] = {VK_CULL_MODE_NONE, VK_CULL_MODE_BACK_BIT, VK_CULL_MODE_FRONT_BIT, VK_CULL_MODE_BACK_BIT};
    const bool wire_on = bits(s, 18, 1);
    VkPipeline p = build_pipeline(stages, vi, bits(s, 17, 1) ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                  wire_on ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL, wire_on ? VK_CULL_MODE_NONE : culls[bits(s, 15, 2)],
                                  blend, bits(s, 10, 1), bits(s, 11, 1), compare[bits(s, 12, 3)], layout_,
                                  VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_D32_SFLOAT, state_samples(s), (s & kStateUpscaleOutputs) != 0,
                                  // Motion vectors belong to the surface in the depth buffer: only draws that write depth write
                                  // them, so a translucent layer over a moving fighter does not replace its motion (gx_d3d12.cpp).
                                  bits(s, 11, 1) ? (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT) : 0);
    return p;
  }

  // ---- Textures ----
  void upload_level(Image& img, uint32_t level, uint32_t w, uint32_t h, const void* rgba) {
    Frame_& f = frames_[slot_];
    const VkDeviceSize bytes = VkDeviceSize(w) * h * 4;
    VkBuffer source = f.ring.buffer; VkDeviceSize offset = 0;
    if (frames_[slot_].ring.used + bytes + 16 <= frames_[slot_].ring.size) {
      offset = ring_alloc(bytes, 16);
      std::memcpy(f.ring.mapped + offset, rgba, bytes);
    } else {   // a texture pack's large picture: its own staging buffer, freed with this frame
      Buffer staging = mapped_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, false);
      std::memcpy(staging.mapped, rgba, bytes);
      source = staging.buffer;
      f.dead_buffers.push_back({staging.buffer, staging.memory});
    }
    barrier(f.upload, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region{};
    region.bufferOffset = offset; region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1}; region.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(f.upload, source, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    f.uploads = true;
  }
  void finish_upload(Image& img) { barrier(frames_[slot_].upload, img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }

  Image* texture(const TextureRef& t) {
    if (auto c = copies_.find(t.addr & 0x3FFFFFFFu); c != copies_.end()) {
      const auto g = copy_guards_.find(c->first);
      if (g == copy_guards_.end() || copy_still_valid(g->second.data(), (uint32_t)g->second.size(), t.data ? &t.data->image : nullptr)) {
        c->second.used = sequence_;
        return &c->second;
      }
      // Something else lies at the copy's address now (Special Melee's Lightning Melee label drew blank:
      // the menu file had been loaded where an EFB copy target had been). The copy is gone.
      host::log("gx: EFB copy at %08X replaced by other data in memory; drawing that texture instead", (unsigned)c->first);
      retire(c->second);
      copies_.erase(c);
      copy_guards_.erase(g);
    }
    if (!t.data || !t.width || !t.height) return nullptr;
    const uint64_t desc[] = {t.data->hash, t.width, t.height, t.format, t.tlut_format, t.mip_levels};
    const uint64_t key = hash_bytes(desc, sizeof desc);
    if (auto i = textures_.find(key); i != textures_.end()) { i->second.used = sequence_; return &i->second; }
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const uint32_t levels = texture_mip_count(t.width, t.height, t.mip_levels);
    Image img = make_image(t.width, t.height, levels, VK_FORMAT_R8G8B8A8_UNORM, usage, VK_IMAGE_ASPECT_COLOR_BIT);
    const uint8_t* data = t.data->image.data(); size_t remaining = t.data->image.size();
    uint32_t w = t.width, h = t.height;
    for (uint32_t level = 0; level < levels; ++level) {
      const uint32_t bytes = texture_level_bytes(w, h, t.format);
      if (bytes > remaining) { destroy(img); throw std::runtime_error("GX texture mip exceeded snapshot bytes"); }
      decode_texture(data, w, h, t.format, t.data->palette.data(), t.tlut_format, decoded_);
      upload_level(img, level, w, h, decoded_.data());
      data += bytes; remaining -= bytes;
      w = std::max(1u, w / 2); h = std::max(1u, h / 2);
    }
    finish_upload(img);
    img.used = sequence_;
    return &textures_.emplace(key, img).first->second;
  }

  VkSampler sampler(uint32_t mode0, uint32_t mode1) {
    const uint64_t key = (uint64_t(mode0) << 32) | mode1;
    if (auto i = samplers_.find(key); i != samplers_.end()) return i->second;
    static const VkSamplerAddressMode wraps[] = {VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                                 VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT};
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    s.addressModeU = wraps[bits(mode0, 0, 2)]; s.addressModeV = wraps[bits(mode0, 2, 2)]; s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    const uint32_t minf = bits(mode0, 5, 3), mip = minf & 3; const bool linear = minf & 4;
    s.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    s.magFilter = bits(mode0, 4, 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    s.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    s.mipLodBias = float(sbits(mode0, 9, 8)) / 32;
    s.minLod = bits(mode1, 0, 8) / 16.0f;
    s.maxLod = mip ? bits(mode1, 8, 8) / 16.0f : 0.0f;
    if (anisotropy_applied_ > 1 && anisotropy_supported_ && linear && bits(mode0, 4, 1)) {
      s.anisotropyEnable = VK_TRUE; s.maxAnisotropy = float(std::clamp(anisotropy_applied_, 1, 16));
    }
    VkSampler out; check(vkCreateSampler(device_, &s, nullptr, &out), "sampler");
    samplers_.emplace(key, out);
    return out;
  }

  // ---- Draws ----
  void draw(const Frame& frame, const DrawCall& dc) {
    const float* vp = reinterpret_cast<const float*>(&dc.xf_regs[0x1A]);
    float x = (vp[3] - vp[0] - 342) * scale_, y = (vp[4] + vp[1] - 342) * scale_;
    float w = vp[0] * 2 * scale_, h = -vp[1] * 2 * scale_;
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    float znear = std::clamp(1 - vp[5] / 16777216.0f, 0.0f, 1.0f), zfar = std::clamp(1 - (vp[5] - vp[2]) / 16777216.0f, 0.0f, 1.0f);
    if (zfar < znear) std::swap(zfar, znear);
    const auto tl = dc.bp.reg[BP_SCISSORTL], br = dc.bp.reg[BP_SCISSORBR], so = dc.bp.reg[BP_SCISSOROFFSET];
    const int ox = bits(so, 0, 10) * 2 - 342, oy = bits(so, 10, 10) * 2 - 342;
    const int l = std::clamp(int(bits(tl, 12, 12)) - ox - 342, 0, EFB_WIDTH), t = std::clamp(int(bits(tl, 0, 12)) - oy - 342, 0, EFB_HEIGHT);
    const int r = std::clamp(int(bits(br, 12, 12)) - ox - 341, 0, EFB_WIDTH), b = std::clamp(int(bits(br, 0, 12)) - oy - 341, 0, EFB_HEIGHT);
    if (r <= l || b <= t) return;
    index_scratch_.clear();
    DrawTopology topology = DrawTopology::Unsupported;
    if (dc.segment_count) {
      for (uint32_t i = 0; i < dc.segment_count; ++i) {
        const auto& seg = frame.segments.at(dc.first_segment + i);
        topology = append_segment_indices(index_scratch_, seg.primitive, seg.vertex_count, seg.first_vertex);
      }
    } else topology = append_segment_indices(index_scratch_, dc.primitive, dc.vertex_count, dc.first_vertex);
    if (index_scratch_.empty()) return;
    VkPipeline p;
    try { p = pipeline(dc, topology); }
    catch (const std::exception& e) {
      if (++pipeline_failures_ <= 5) host::log("%s", e.what());
      return;
    }
    if (p == VK_NULL_HANDLE) return;   // its pipeline (and the ubershaders' for its state) is still being built: drawn from the next frame it is ready
    const bool uber = uber_draw_;
    Frame_& f = frames_[slot_];
    begin_efb();
    // Textures first: an upload goes to the upload buffer, which runs before this frame's draws.
    VkDescriptorImageInfo images[8]{}, samplers[8]{};
    for (int unit = 0; unit < 8; ++unit) {
      Image* img = nullptr;
      if (dc.textures[unit].used) img = texture(dc.textures[unit]);
      if (!img) img = &white_;
      if (img->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {   // an EFB copy drawn this frame
        end_efb(); barrier(f.cmd, *img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); begin_efb();
      }
      images[unit] = {VK_NULL_HANDLE, img->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      samplers[unit] = {sampler(dc.textures[unit].mode0, dc.textures[unit].mode1), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    }
    VSConstants vc{}; PSConstants pc{};
    fill_vs_constants(dc, vc, scale_);
    fill_ps_constants(dc, pc, scale_);
    const VkDeviceSize align = std::max<VkDeviceSize>(limits_.minUniformBufferOffsetAlignment, 16);
    const VkDeviceSize vs_at = ring_alloc(sizeof vc, align), ps_at = ring_alloc(sizeof pc, align);
    std::memcpy(f.ring.mapped + vs_at, &vc, sizeof vc); std::memcpy(f.ring.mapped + ps_at, &pc, sizeof pc);
    // The ubershaders' block (binding 4): its own constants, or, for any other draw (whose shaders never
    // read it), the pixel constants' place, so the binding always points at something.
    VkDeviceSize uber_at = ps_at;
    if (uber) { uber_at = ring_alloc(sizeof(UberConstants), align); std::memcpy(f.ring.mapped + uber_at, &uber_constants_, sizeof(UberConstants)); }
    static_assert(sizeof(PSConstants) >= sizeof(UberConstants), "binding 4 reads the pixel constants' place in other draws");
    const VkDeviceSize index_at = ring_alloc(index_scratch_.size() * 4, 4);
    std::memcpy(f.ring.mapped + index_at, index_scratch_.data(), index_scratch_.size() * 4);
    // Pushed (push_descriptors_on_): the constants' place in the ring is in the write. Otherwise a set
    // from this frame's pool, with the places as dynamic offsets.
    VkDescriptorSet set = VK_NULL_HANDLE;
    bool set_written = false;
    std::array<uint64_t, 16> set_key{};
    if (!push_descriptors_on_) {
      for (int unit = 0; unit < 8; ++unit) {
        set_key[unit] = (uint64_t)images[unit].imageView;
        set_key[8 + unit] = (uint64_t)samplers[unit].sampler;
      }
      if (auto it = f.sets.find(set_key); it != f.sets.end()) { set = it->second; set_written = true; }
      else {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = f.pool; ai.descriptorSetCount = 1; ai.pSetLayouts = &set_layout_;
        if (vkAllocateDescriptorSets(device_, &ai, &set) != VK_SUCCESS) { if (++pool_exhausted_ <= 3) host::log("vulkan: more than 8192 texture sets in one frame; the rest were skipped"); return; }
      }
    }
    const VkDescriptorType constants = push_descriptors_on_ ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    VkDescriptorBufferInfo vsb{f.ring.buffer, push_descriptors_on_ ? vs_at : 0, sizeof vc}, psb{f.ring.buffer, push_descriptors_on_ ? ps_at : 0, sizeof pc};
    VkDescriptorBufferInfo ubb{f.ring.buffer, push_descriptors_on_ ? uber_at : 0, sizeof(UberConstants)};
    VkWriteDescriptorSet writes[5]{};
    for (auto& wr : writes) wr.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, wr.dstSet = set;
    writes[0].dstBinding = kBindingVS; writes[0].descriptorCount = 1; writes[0].descriptorType = constants; writes[0].pBufferInfo = &vsb;
    writes[1].dstBinding = kBindingPS; writes[1].descriptorCount = 1; writes[1].descriptorType = constants; writes[1].pBufferInfo = &psb;
    writes[2].dstBinding = kBindingTex; writes[2].descriptorCount = 8; writes[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; writes[2].pImageInfo = images;
    writes[3].dstBinding = kBindingSamp; writes[3].descriptorCount = 8; writes[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; writes[3].pImageInfo = samplers;
    writes[4].dstBinding = kBindingUber; writes[4].descriptorCount = 1; writes[4].descriptorType = constants; writes[4].pBufferInfo = &ubb;
    if (!push_descriptors_on_ && !set_written) { vkUpdateDescriptorSets(device_, 5, writes, 0, nullptr); f.sets.emplace(set_key, set); }
    if (p != bound_pipeline_) { vkCmdBindPipeline(f.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p); bound_pipeline_ = p; }
    if (push_descriptors_on_) {
      vkCmdPushDescriptorSetKHR(f.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 5, writes);
    } else {
      const uint32_t offsets[] = {(uint32_t)vs_at, (uint32_t)ps_at, (uint32_t)uber_at};   // binding order
      vkCmdBindDescriptorSets(f.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 3, offsets);
    }
    // Melee's viewport is top-down like Direct3D's: a negative height gives the same mapping.
    VkViewport viewport{x, y + std::max(h, 1.0f), std::max(w, 1.0f), -std::max(h, 1.0f), znear, zfar};
    vkCmdSetViewport(f.cmd, 0, 1, &viewport);
    VkRect2D scissor{{l * scale_, t * scale_}, {uint32_t((r - l) * scale_), uint32_t((b - t) * scale_)}};
    vkCmdSetScissor(f.cmd, 0, 1, &scissor);
    vkCmdBindVertexBuffers(f.cmd, 0, 1, &vertex_buffer_, &vertex_offset_);
    vkCmdBindIndexBuffer(f.cmd, f.ring.buffer, index_at, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(f.cmd, (uint32_t)index_scratch_.size(), 1, 0, 0, 0);
  }

  void clear(const EfbCopy& c) {
    begin_efb();
    const uint32_t colour = c.clear_color;
    VkClearAttachment att[2]{};
    att[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; att[0].colorAttachment = 0;
    att[0].clearValue.color = {{((colour >> 16) & 255) / 255.0f, ((colour >> 8) & 255) / 255.0f, (colour & 255) / 255.0f, (colour >> 24) / 255.0f}};
    att[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT; att[1].clearValue.depthStencil = {float(1 - c.clear_z / 16777215.0), 0};
    const uint32_t x0 = std::min(c.src_x * scale_, width_), y0 = std::min(c.src_y * scale_, height_);
    const uint32_t w = std::min(c.src_w * scale_, width_ - x0), h = std::min(c.src_h * scale_, height_ - y0);
    if (!w || !h) return;
    VkClearRect rect{{{(int32_t)x0, (int32_t)y0}, {w, h}}, 0, 1};
    vkCmdClearAttachments(frames_[slot_].cmd, 2, att, 1, &rect);
  }

  void blit(VkCommandBuffer cmd, VkPipeline p, const Image& source, VkSampler s, const BlitConstants& constants) {
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = frames_[slot_].pool; ai.descriptorSetCount = 1; ai.pSetLayouts = &blit_set_layout_;
    VkDescriptorSet set; check(vkAllocateDescriptorSets(device_, &ai, &set), "blit descriptors");
    VkDescriptorImageInfo image{VK_NULL_HANDLE, source.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, smp{s, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    VkWriteDescriptorSet w[2]{};
    w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &image, nullptr, nullptr};
    w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smp, nullptr, nullptr};
    vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, blit_layout_, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(cmd, blit_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants, &constants);
    vkCmdDraw(cmd, 3, 1, 0, 0);
  }

  void copy(const EfbCopy& c) {
    if (!c.src_w || !c.src_h) return;
    const uint32_t w = std::max(1u, c.src_w / (c.half_scale ? 2 : 1)) * scale_, h = std::max(1u, c.src_h / (c.half_scale ? 2 : 1)) * scale_;
    Image& e = copies_[c.dest_addr & 0x3FFFFFFFu];
    copy_guards_[c.dest_addr & 0x3FFFFFFFu].assign(c.guard, c.guard + c.guard_len);
    if (!e.image || e.width != w || e.height != h) {
      retire(e);
      e = make_image(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    }
    e.used = sequence_;
    Frame_& f = frames_[slot_];
    end_efb();
    Image& source = c.is_depth ? efb_depth_ : efb_color_;
    barrier(f.cmd, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, c.is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
    barrier(f.cmd, e, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (render_passes_) {
      if (!e.framebuffer) e.framebuffer = make_framebuffer(copy_pass_, &e.view, 1, w, h);
      begin_pass(f.cmd, copy_pass_, e.framebuffer, {w, h}, nullptr, 0);
    } else {
      VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      color.imageView = e.view; color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
      info.renderArea = {{0, 0}, {w, h}}; info.layerCount = 1; info.colorAttachmentCount = 1; info.pColorAttachments = &color;
      vkCmdBeginRendering(f.cmd, &info);
    }
    VkViewport viewport{0, 0, float(w), float(h), 0, 1}; VkRect2D scissor{{0, 0}, {w, h}};
    vkCmdSetViewport(f.cmd, 0, 1, &viewport); vkCmdSetScissor(f.cmd, 0, 1, &scissor);
    BlitConstants k{};
    k.rect[0] = c.src_w / float(EFB_WIDTH); k.rect[1] = c.src_h / float(EFB_HEIGHT);
    k.rect[2] = c.src_x / float(EFB_WIDTH); k.rect[3] = c.src_y / float(EFB_HEIGHT);
    k.kind[0] = c.is_depth ? 2 : (c.efb_alpha ? 0 : 1);
    blit(f.cmd, copy_pipeline_, source, c.is_depth ? nearest_ : linear_, k);
    if (render_passes_) vkCmdEndRenderPass(f.cmd); else vkCmdEndRendering(f.cmd);
    barrier(f.cmd, e, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    barrier(f.cmd, source, c.is_depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            c.is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
  }

  void present(const EfbCopy& c, int test_fill) {
    Frame_& f = frames_[slot_];
    tapped_ = false;
    if (PresentPacer* pacer = present_pacer(); pacer && pacer->wants_pixels()) tap_picture(c);
    // A V-Sync change asks for another present mode: the swapchain is made again for it.
    if (present_synced_ != synced_wanted()) swapchain_dirty_ = true;
    if (swapchain_dirty_) {
      const BeamPresenter::Hold keep(beam_presenter_);
      idle();
      create_swapchain();
      if (swapchain_dirty_) return;   // minimized, or exclusive fullscreen refused (made again plain next frame)
    }
    // Beam simulator: the picture goes into a composed image of the window's size, one nothing is scanning;
    // beam_presenter_ shows it over the cycle's refreshes, each its own swapchain image.
    if (beam_n_) {
      if (opts_.widescreen != widescreen_sent_) { widescreen_sent_ = opts_.widescreen; slippi::request_widescreen(opts_.widescreen); }
      const int into = beam_into_ >= 0 ? beam_into_ : beam_presenter_.schedule.compose_target();
      end_efb();
      barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      draw_window(c, test_fill, beam_img_[into].image, beam_img_[into].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      beam_into_ = into;
      return;
    }
    // With three swapchain images and one frame in line this never waits on the display; the time
    // is counted all the same (presentation_wait_seconds), so a driver that does queue here shows up.
    const double acquire_start = host::now_seconds();
    const VkResult r = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, f.acquired, VK_NULL_HANDLE, &image_index_);
    acquire_wait_ = host::now_seconds() - acquire_start;
    if (r == VK_ERROR_OUT_OF_DATE_KHR || exclusive_lost(r)) { swapchain_dirty_ = true; return; }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) check(r, "acquire");
    if (r == VK_SUBOPTIMAL_KHR) swapchain_dirty_ = true;
    acquired_ = true;
    // The widescreen setting also drives Slippi's widescreen code (a game change, not drawing).
    if (opts_.widescreen != widescreen_sent_) { widescreen_sent_ = opts_.widescreen; slippi::request_widescreen(opts_.widescreen); }
    end_efb();
    barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    draw_window(c, test_fill, swap_images_[image_index_], swap_views_[image_index_], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  }

  // Groovy MiSTer output: the display copy's rectangle of the EFB into a host-visible buffer, read
  // by the pacer once the frame's fence has signalled (end_frame). Independent of the swapchain, so
  // the stream goes on while the window is minimized.
  void tap_picture(const EfbCopy& c) {
    Frame_& f = frames_[slot_];
    const uint32_t x = std::min(c.src_x * (uint32_t)scale_, width_ - 1), y = std::min(c.src_y * (uint32_t)scale_, height_ - 1);
    const uint32_t w = std::min(std::max(c.src_w, 1u) * (uint32_t)scale_, width_ - x);
    const uint32_t h = std::min(std::max(c.src_h, 1u) * (uint32_t)scale_, height_ - y);
    const VkDeviceSize bytes = VkDeviceSize(w) * h * 4;
    if (readback_.size < bytes) {
      if (readback_.buffer) { idle(); vkDestroyBuffer(device_, readback_.buffer, nullptr); vkFreeMemory(device_, readback_.memory, nullptr); }
      readback_ = mapped_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    }
    end_efb();
    barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy region{};
    region.bufferRowLength = w; region.bufferImageHeight = h;
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageOffset = {(int32_t)x, (int32_t)y, 0}; region.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(f.cmd, efb_color_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &region);
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(f.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
    barrier(f.cmd, efb_color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    tap_w_ = w; tap_h_ = h;
    tapped_ = true;
  }

  // The window's picture into `target` (a swapchain image): black bars and the picture, or the
  // display latency test's fill.
  void draw_window(const EfbCopy& c, int test_fill, VkImage target, VkImageView view, VkImageLayout final_layout) {
    Frame_& f = frames_[slot_];
    raw_barrier(f.cmd, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const int w = (int)swap_extent_.width, h = (int)swap_extent_.height;
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = view; color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    const float fill = test_fill > 0 ? 1.0f : 0.0f;
    color.clearValue.color = {{fill, fill, fill, 1}};
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, swap_extent_}; info.layerCount = 1; info.colorAttachmentCount = 1; info.pColorAttachments = &color;
    if (f.timers) { vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, f.timers, 1); f.timer_mask |= 2; }
    if (render_passes_) {
      VkClearValue clear{}; clear.color = color.clearValue.color;
      begin_pass(f.cmd, present_pass_, swap_framebuffers_[image_index_], swap_extent_, &clear, 1);
    } else vkCmdBeginRendering(f.cmd, &info);
    pic_rect_[0] = 0; pic_rect_[1] = 0; pic_rect_[2] = (float)w; pic_rect_[3] = (float)h;   // the latency test fills the window
    if (test_fill < 0) {
      const double aspect = presented_aspect(opts_, w, h);
      int pw = w, ph = (int)std::lround(w / aspect);
      if (ph > h) { ph = h; pw = (int)std::lround(h * aspect); }
      const float vx = std::floor((w - pw) * 0.5f), vy = std::floor((h - ph) * 0.5f);
      pic_rect_[0] = vx; pic_rect_[1] = vy; pic_rect_[2] = (float)pw; pic_rect_[3] = (float)ph;
      VkViewport viewport{vx, vy, float(pw), float(ph), 0, 1};
      VkRect2D scissor{{0, 0}, swap_extent_};
      vkCmdSetViewport(f.cmd, 0, 1, &viewport); vkCmdSetScissor(f.cmd, 0, 1, &scissor);
      BlitConstants k{};
      const uint32_t sw = std::max(c.src_w, 1u), sh = std::max(c.src_h, 1u);
      k.rect[0] = sw / float(EFB_WIDTH); k.rect[1] = sh / float(EFB_HEIGHT);
      k.rect[2] = c.src_x / float(EFB_WIDTH); k.rect[3] = c.src_y / float(EFB_HEIGHT);
      k.box[0] = k.rect[0] / float(pw); k.box[1] = k.rect[1] / float(ph);
      if (opts_.deflicker) k.box[2] = 1.0f / EFB_HEIGHT;
      k.kind[0] = 3;
      k.kind[1] = std::clamp((int)std::ceil(float(sw * scale_) / float(pw)), 1, 8);
      k.kind[2] = std::clamp((int)std::ceil(float(sh * scale_) / float(ph)), 1, 8);
      // CRT mode: each EFB pixel exactly once across the mode's columns (no blend between neighbours).
      blit(f.cmd, present_pipeline_, efb_color_, opts_.crt ? nearest_ : linear_, k);
      // The ping display in the black bar at the left (gx_osd.h): its pictures, pixel for pixel, through the same blit.
      const int bar_w = opts_.crt ? 0 : (int)vx;
      osd::set_window(bar_w, h, scale_);
      g_picture_aspect.store((float)aspect, std::memory_order_relaxed);
      g_drawn_scale.store(scale_, std::memory_order_relaxed);
      if (c.ping_bar)
        for (const osd::LinePicture& p : osd::bar_lines(bar_w, h)) {
          Image* picture = texture(osd::texture_of<TextureRef>(p));
          if (!picture) continue;
          VkViewport at{float(p.x), float(p.y), float(p.w), float(p.h), 0, 1};
          vkCmdSetViewport(f.cmd, 0, 1, &at);
          BlitConstants whole{};
          whole.rect[0] = whole.rect[1] = 1; whole.kind[0] = 3; whole.kind[1] = whole.kind[2] = 1;
          blit(f.cmd, present_pipeline_, *picture, nearest_, whole);
        }
    }
    if (render_passes_) vkCmdEndRenderPass(f.cmd); else vkCmdEndRendering(f.cmd);
    if (f.timers) { vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, f.timers, 2); f.timer_mask |= 4; }
    raw_barrier(f.cmd, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, final_layout);
  }

  // ---- The CRT beam simulator (beam_shader.h) ----
  // Each game frame is composed once at the window's size (present -> draw_window into beam_img_), then scanned over N
  // refreshes by a thread of its own (beam_presenter.h): each a swapchain image drawn by the beam pass for its place
  // in the cycle and presented FIFO. The game does not wait for them.

  void init_beam() {
    host::log("vulkan: building the CRT beam simulator");
    beam_vs_ = module(spirv_for(std::string("#define BEAM_VULKAN 1\n#define VERTEX 1\n") + kBeamShader, true));
    beam_ps_ = module(spirv_for(std::string("#define BEAM_VULKAN 1\n") + kBeamShader, false));
    VkDescriptorSetLayoutBinding b[2]{};
    b[0] = {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    b[1] = {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 2; li.pBindings = b;
    check(vkCreateDescriptorSetLayout(device_, &li, nullptr, &beam_set_layout_), "beam descriptor layout");
    VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(BeamConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1; pl.pSetLayouts = &beam_set_layout_; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &push;
    check(vkCreatePipelineLayout(device_, &pl, nullptr, &beam_layout_), "beam pipeline layout");
    // One set per (this cycle's picture, the previous one) pair of the composed images.
    constexpr uint32_t kSets = kBeamPictures * kBeamPictures;
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 * kSets};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = kSets; dp.poolSizeCount = 1; dp.pPoolSizes = &size;
    check(vkCreateDescriptorPool(device_, &dp, nullptr, &beam_pool_), "beam descriptor pool");
    VkDescriptorSetLayout layouts[kSets];
    std::fill(std::begin(layouts), std::end(layouts), beam_set_layout_);
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = beam_pool_; ai.descriptorSetCount = kSets; ai.pSetLayouts = layouts;
    check(vkAllocateDescriptorSets(device_, &ai, beam_sets_), "beam descriptors");
    // Per refresh: a command buffer, its fence, and the semaphore its swapchain image is acquired
    // with. A slot comes round again kBeamSlots refreshes later, its fence long signalled by then.
    for (BeamSlot& slot : beam_slots_) {
      VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
      pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT; pool.queueFamilyIndex = queue_family_;
      check(vkCreateCommandPool(device_, &pool, nullptr, &slot.pool), "beam command pool");
      VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
      alloc.commandPool = slot.pool; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 1;
      check(vkAllocateCommandBuffers(device_, &alloc, &slot.cmd), "beam command buffer");
      VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
      check(vkCreateFence(device_, &fence, nullptr, &slot.fence), "beam fence");
      VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      check(vkCreateSemaphore(device_, &sem, nullptr, &slot.acquired), "beam semaphore");
      VkFenceCreateInfo room{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
      check(vkCreateFence(device_, &room, nullptr, &slot.room), "beam image fence");
    }
    for (VkFence& ready : beam_ready_) {
      VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
      check(vkCreateFence(device_, &fence, nullptr, &ready), "beam picture fence");
    }
    if (beam_queue_ == queue_) host::log("vulkan: CRT beam simulator: this GPU has one queue; its refreshes wait for the game's GPU work");
    beam_resize();
    beam_presenter_.start("vulkan", (HWND)window_.window, [this](const BeamPresenter::Pick& pick) { return beam_show(pick); },
                          [this](int i) { return vkGetFenceStatus(device_, beam_ready_[i]) != VK_NOT_READY; });
  }

  // The composed pictures at the swapchain's size, and N for the display's refresh rate. Called with
  // the GPU idle (the constructor, or create_swapchain after present()'s idle()).
  void beam_resize() {
    for (Image& img : beam_img_) destroy(img);
    beam_into_ = -1;
    beam_presenter_.configure(0, 0, false, true);
    if (!swapchain_ || !swap_extent_.width || !swap_extent_.height) { beam_n_ = 0; return; }   // minimized at start: again with the swapchain
    // The pass draws into swapchain images: built (again) for their format.
    if (beam_pipeline_ && beam_pipeline_format_ != swap_format_) { vkDestroyPipeline(device_, beam_pipeline_, nullptr); beam_pipeline_ = VK_NULL_HANDLE; }
    if (!beam_pipeline_) {
      VkPipelineShaderStageCreateInfo stages[2]{};
      stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, beam_vs_, "main", nullptr};
      stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, beam_ps_, "main", nullptr};
      VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
      VkPipelineColorBlendAttachmentState blend{}; blend.colorWriteMask = 0xF;
      beam_pipeline_ = build_pipeline(stages, vi, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, blend,
                                      false, false, VK_COMPARE_OP_ALWAYS, beam_layout_, swap_format_, VK_FORMAT_UNDEFINED);
      beam_pipeline_format_ = swap_format_;
    }
    for (Image& img : beam_img_)
      img = make_image(swap_extent_.width, swap_extent_.height, 1, swap_format_,
                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    for (int cur = 0; cur < kBeamPictures; ++cur)
      for (int prev = 0; prev < kBeamPictures; ++prev) {
        VkDescriptorImageInfo images[2] = {{VK_NULL_HANDLE, beam_img_[cur].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                           {VK_NULL_HANDLE, beam_img_[prev].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = beam_sets_[cur * kBeamPictures + prev]; w.dstBinding = 0; w.descriptorCount = 2;
        w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w.pImageInfo = images;
        vkUpdateDescriptorSets(device_, 1, &w, 0, nullptr);
      }
    // N from the display the window is on (the rate DisplayConfig reports, e.g. 300 or 299.97), logged, and the
    // game's pacer for it (beam_pacer.h).
    beam_n_ = beam_setup(beam_pacer_, "vulkan", beam_n_, &beam_logged_, opts_);
    if (beam_n_) beam_presenter_.configure(beam_n_, host::window_refresh_rate(), opts_.beam_lcd, opts_.beam_timing == 0);
  }

  void destroy_beam() {
    for (Image& img : beam_img_) destroy(img);
    for (BeamSlot& slot : beam_slots_) {
      if (slot.fence) vkDestroyFence(device_, slot.fence, nullptr);
      if (slot.acquired) vkDestroySemaphore(device_, slot.acquired, nullptr);
      if (slot.pool) vkDestroyCommandPool(device_, slot.pool, nullptr);
      slot = BeamSlot{};
      if (slot.room) vkDestroyFence(device_, slot.room, nullptr);
    }
    for (VkFence& ready : beam_ready_) { if (ready) vkDestroyFence(device_, ready, nullptr); ready = VK_NULL_HANDLE; }
    if (beam_pool_) vkDestroyDescriptorPool(device_, beam_pool_, nullptr);
    if (beam_pipeline_) vkDestroyPipeline(device_, beam_pipeline_, nullptr);
    if (beam_layout_) vkDestroyPipelineLayout(device_, beam_layout_, nullptr);
    if (beam_set_layout_) vkDestroyDescriptorSetLayout(device_, beam_set_layout_, nullptr);
    if (beam_vs_) vkDestroyShaderModule(device_, beam_vs_, nullptr);
    if (beam_ps_) vkDestroyShaderModule(device_, beam_ps_, nullptr);
    beam_pool_ = VK_NULL_HANDLE; beam_pipeline_ = VK_NULL_HANDLE; beam_layout_ = VK_NULL_HANDLE;
    beam_set_layout_ = VK_NULL_HANDLE; beam_vs_ = beam_ps_ = VK_NULL_HANDLE;
  }

  struct BeamSlot;
  // One refresh's beam pass into swapchain image `index`, submitted (not presented).
  void beam_pass(BeamSlot& slot, uint32_t index, VkDescriptorSet set, const BeamConstants& k) {
    vkResetFences(device_, 1, &slot.fence);
    vkResetCommandPool(device_, slot.pool, 0);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(slot.cmd, &begin), "begin beam");
    raw_barrier(slot.cmd, swap_images_[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = swap_views_[index]; color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;   // every pixel is written
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, swap_extent_}; info.layerCount = 1; info.colorAttachmentCount = 1; info.pColorAttachments = &color;
    vkCmdBeginRendering(slot.cmd, &info);
    VkViewport viewport{0, 0, float(swap_extent_.width), float(swap_extent_.height), 0, 1};
    VkRect2D scissor{{0, 0}, swap_extent_};
    vkCmdSetViewport(slot.cmd, 0, 1, &viewport); vkCmdSetScissor(slot.cmd, 0, 1, &scissor);
    vkCmdBindPipeline(slot.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, beam_pipeline_);
    vkCmdBindDescriptorSets(slot.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, beam_layout_, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(slot.cmd, beam_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof k, &k);
    vkCmdDraw(slot.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(slot.cmd);
    raw_barrier(slot.cmd, swap_images_[index], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    check(vkEndCommandBuffer(slot.cmd), "end beam");
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &slot.acquired; submit.pWaitDstStageMask = &wait_stage;
    submit.commandBufferCount = 1; submit.pCommandBuffers = &slot.cmd;
    submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &swap_done_[index];
    { std::lock_guard<std::recursive_mutex> queue_lock(beam_mutex()); check(vkQueueSubmit(beam_queue_, 1, &submit, slot.fence), "submit beam"); }
  }

  // One refresh of the scan, once there is room for it, on beam_presenter_'s thread. False: nothing was shown; a swapchain
  // that no longer fits is made again by the game's next picture (present).
  bool beam_show(const BeamPresenter::Pick& pick) {
    if (!swapchain_ || swapchain_dirty_) return false;
    BeamSlot& slot = beam_slots_[beam_slot_];
    vkWaitForFences(device_, 1, &slot.fence, VK_TRUE, UINT64_MAX);
    if (slot.room_due) { vkWaitForFences(device_, 1, &slot.room, VK_TRUE, UINT64_MAX); slot.room_due = false; }
    vkResetFences(device_, 1, &slot.room);
    uint32_t index = 0;
    const VkResult r = vkAcquireNextImageKHR(device_, swapchain_, 100000000ull, slot.acquired, slot.room, &index);
    if (r == VK_TIMEOUT || r == VK_NOT_READY) return false;   // hidden, or the display asleep
    if (r != VK_SUCCESS) swapchain_dirty_ = true;
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { exclusive_lost(r); return false; }
    // The image is named before it is free (measured on an NVIDIA GPU: at once). Waiting here until it is keeps the part of
    // the scan as late as it can be picked, and on a GPU with one queue the game's work from queueing behind it.
    slot.room_due = vkWaitForFences(device_, 1, &slot.room, VK_TRUE, 1000000000ull) != VK_SUCCESS;
    const BeamShow s = pick();
    beam_slot_ = (beam_slot_ + 1) % kBeamSlots;
    VkResult pr = VK_SUCCESS;
    try {
      beam_pass(slot, index, beam_sets_[s.cur * kBeamPictures + s.prev],
                beam_constants(pic_rect_, s.n, s.prev_n, s.k, opts_.beam_gain_pct, opts_.beam_gamma, opts_.beam_scan, opts_.beam_pos_pct));
      VkPresentInfoKHR p{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
      p.waitSemaphoreCount = 1; p.pWaitSemaphores = &swap_done_[index];
      p.swapchainCount = 1; p.pSwapchains = &swapchain_; p.pImageIndices = &index;
      std::lock_guard<std::recursive_mutex> queue_lock(beam_mutex());
      pr = vkQueuePresentKHR(beam_queue_, &p);
    } catch (const std::exception& e) {   // the device lost: the game's next frame says so and ends
      host::log("vulkan: CRT beam simulator: %s", e.what());
      swapchain_dirty_ = true;
      return false;
    }
    if (pr == VK_SUCCESS) return true;
    swapchain_dirty_ = true;
    exclusive_lost(pr);
    return pr == VK_SUBOPTIMAL_KHR;
  }

  // Textures and EFB copies nothing drew for a while go; the GPU is done with them by then.
  void trim() {
    if (sequence_ % 600) return;
    for (auto it = textures_.begin(); it != textures_.end();) {
      if (sequence_ - it->second.used > 1800) {
        retire(it->second); it = textures_.erase(it);
      } else ++it;
    }
    for (auto it = copies_.begin(); it != copies_.end();) {
      if (sequence_ - it->second.used > 1800) { retire(it->second); copy_guards_.erase(it->first); it = copies_.erase(it); } else ++it;
    }
  }


  VulkanWindow window_;
  RenderOptions opts_;
  int client_w_, client_h_;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkPhysicalDeviceLimits limits_{};
  std::string device_name_;
  uint32_t queue_family_ = 0;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE, beam_queue_ = VK_NULL_HANDLE;   // the beam's own, or the same one
  uint32_t queues_offered_ = 1;
  VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
  bool anisotropy_supported_ = false;
  Heap heap_;
  VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE, blit_set_layout_ = VK_NULL_HANDLE;
  VkPipelineLayout layout_ = VK_NULL_HANDLE, blit_layout_ = VK_NULL_HANDLE;
  std::array<Frame_, kFrames> frames_{};
  int slot_ = 0;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  // NVIDIA Reflex (VK_NV_low_latency2): reflex_on_ when the device has it; reflex_swapchain_ when the
  // current swapchain was made with latency mode. reflex_mutex_ guards the swapchain between the
  // game's thread (sleep, its marker) and the GX thread (markers, remaking it).
  bool reflex_on_ = false, reflex_swapchain_ = false;
  std::recursive_mutex reflex_mutex_;
  std::atomic<int> reflex_applied_{-1};   // the sleep mode set on this swapchain (-1: none yet)
  int reflex_logged_ = -1;
  VkSemaphore reflex_semaphore_ = VK_NULL_HANDLE;
  uint64_t reflex_value_ = 0;             // the timeline value the last sleep signals
  uint64_t reflex_frame_id_ = 0;          // the game frame the picture in progress ends (GX thread)
  uint64_t reflex_last_present_ = 0;
  PFN_vkSetLatencySleepModeNV set_latency_sleep_mode_ = nullptr;
  PFN_vkLatencySleepNV latency_sleep_ = nullptr;
  PFN_vkSetLatencyMarkerNV set_latency_marker_ = nullptr;
  PFN_vkWaitSemaphores wait_semaphores_ = nullptr;
  VkFormat swap_format_ = VK_FORMAT_UNDEFINED;
  VkExtent2D swap_extent_{};
  VkPresentModeKHR present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
  Buffer readback_;                 // Groovy MiSTer output: the picture for the CPU (tap_picture)
  uint32_t tap_w_ = 0, tap_h_ = 0;
  bool tapped_ = false;
  std::vector<VkImage> swap_images_;
  std::vector<VkImageView> swap_views_;
  std::vector<VkSemaphore> swap_done_;
  std::atomic<bool> swapchain_dirty_{false};   // the beam's thread finds it out too
  bool acquired_ = false;
  uint32_t image_index_ = 0;
  int scale_ = 1;
  uint32_t width_ = 0, height_ = 0;
  Image efb_color_, efb_depth_, white_, msaa_color_, msaa_depth_;
  VkSampleCountFlagBits samples_ = VK_SAMPLE_COUNT_1_BIT;
  int msaa_applied_ = 1;
  bool msaa_logged_ = false;
  bool efb_cleared_ = false, pending_white_ = false, rendering_ = false;
  VkShaderModule blit_vs_ = VK_NULL_HANDLE, blit_ps_ = VK_NULL_HANDLE;
  VkPipeline copy_pipeline_ = VK_NULL_HANDLE, present_pipeline_ = VK_NULL_HANDLE, bound_pipeline_ = VK_NULL_HANDLE;
  VkSampler linear_ = VK_NULL_HANDLE, nearest_ = VK_NULL_HANDLE;
  std::unordered_map<uint64_t, VkShaderModule> modules_;
  std::unordered_map<PipelineKey, VkPipeline, PipelineKeyHash> pipelines_;
  std::unordered_map<uint64_t, Image> textures_, copies_;
  std::unordered_map<uint64_t, std::vector<uint8_t>> copy_guards_;   // EfbCopy::guard of each copy
  std::unordered_map<uint64_t, VkSampler> samplers_;
  std::vector<uint8_t> decoded_;
  std::vector<uint32_t> index_scratch_;
  VkBuffer vertex_buffer_ = VK_NULL_HANDLE;   // this frame's vertices, in its slot's ring
  VkDeviceSize vertex_offset_ = 0;
  // A frame sent in parts (submit_partial): recording has begun, how many commands are recorded,
  // the vertex region and how many vertices are in it.
  bool in_frame_ = false, skip_rest_ = false;
  size_t done_commands_ = 0, staged_vertices_ = 0;
  VkDeviceSize vertex_reserve_ = 0;
  uint64_t parts_sent_ = 0;
  uint64_t sequence_ = 0;
  uint32_t presented_ = 0;
  int anisotropy_applied_ = 0;
  int pipeline_failures_ = 0, pool_exhausted_ = 0, ring_overflows_ = 0;
  bool widescreen_sent_ = false;
  // ---- GPU timers, validation ----
  uint32_t timestamp_bits_ = 0;
  uint64_t frame_counter_ = 0;
  double gpu_frame_ms_ = 0, gpu_present_ms_ = 0;
  uint32_t gpu_frame_samples_ = 0, gpu_present_samples_ = 0;
  bool validation_on_ = false;
  VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
  // ---- The display ----
  bool surface_caps2_on_ = false;
  bool push_descriptors_on_ = false;   // VK_KHR_push_descriptor: draws push their bindings (create_layouts, draw)
  bool fse_supported_ = false, fse_failed_ = false, fse_worked_ = false, fse_logged_ = false, want_exclusive_ = false;
  bool toggle_exclusive_ = false;   // Alt+Enter left exclusive fullscreen: the next one goes back to it
  FullscreenState fullscreen_state_;
  double acquire_wait_ = 0;
  bool present_synced_ = true;
  // ---- Versions, render passes (drivers before Vulkan 1.3: CRT Emudriver's are 1.1) ----
  uint32_t instance_version_ = VK_API_VERSION_1_0, device_version_ = VK_API_VERSION_1_0;
  bool render_passes_ = false;
  VkRenderPass efb_pass_clear_ = VK_NULL_HANDLE, efb_pass_load_ = VK_NULL_HANDLE;   // colour + depth, cleared or kept
  VkRenderPass copy_pass_ = VK_NULL_HANDLE, present_pass_ = VK_NULL_HANDLE;
  VkFramebuffer efb_framebuffer_ = VK_NULL_HANDLE;
  std::vector<VkFramebuffer> swap_framebuffers_;
  mutable double stat_acquire_ = 0, stat_present_ = 0;
  mutable uint64_t stat_frames_ = 0;
  // ---- The CRT beam simulator ----
  static constexpr int kBeamSlots = 4;
  struct BeamSlot { VkCommandPool pool = VK_NULL_HANDLE; VkCommandBuffer cmd = VK_NULL_HANDLE; VkFence fence = VK_NULL_HANDLE; VkSemaphore acquired = VK_NULL_HANDLE; VkFence room = VK_NULL_HANDLE; bool room_due = false; };
  bool beam_on_ = false;              // asked for and possible here (resources built); beam_n_ says whether it runs
  int beam_n_ = 0;                    // refreshes per game frame for the current display; 0: off (normal presents)
  bool beam_logged_ = false;
  Image beam_img_[kBeamPictures];     // composed pictures at the window's size
  VkFence beam_ready_[kBeamPictures] = {};   // signalled when the GPU has finished each
  int beam_into_ = -1;                // composed this frame, to publish once submitted
  float pic_rect_[4] = {0, 0, 1, 1};  // the picture's rectangle in the window (draw_window), for the scan
  VkShaderModule beam_vs_ = VK_NULL_HANDLE, beam_ps_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout beam_set_layout_ = VK_NULL_HANDLE;
  VkPipelineLayout beam_layout_ = VK_NULL_HANDLE;
  VkPipeline beam_pipeline_ = VK_NULL_HANDLE;
  VkFormat beam_pipeline_format_ = VK_FORMAT_UNDEFINED;
  VkDescriptorPool beam_pool_ = VK_NULL_HANDLE;
  VkDescriptorSet beam_sets_[kBeamPictures * kBeamPictures] = {};  // [cur * kBeamPictures + prev]
  std::array<BeamSlot, kBeamSlots> beam_slots_{};
  int beam_slot_ = 0;
  BeamPacer beam_pacer_;
  std::recursive_mutex queue_mutex_;   // queue_ is one thread's at a time: beam_presenter_'s thread submits and presents too
  std::recursive_mutex beam_queue_mutex_;
  std::recursive_mutex& beam_mutex() { return beam_queue_ == queue_ ? queue_mutex_ : beam_queue_mutex_; }
  BeamPresenter beam_presenter_{beam_pacer_};   // whoever touches the beam or the swapchain takes it first
};

}  // namespace

int vulkan_failed_starts() {
  std::ifstream f(shader_cache_dir() / "startup.pending", std::ios::binary);
  if (!f) return 0;
  int n = 0;
  return (f >> n) && n > 0 ? n : 1;
}

void vulkan_forget_failed_starts() {
  std::error_code ec;
  std::filesystem::remove(shader_cache_dir() / "startup.pending", ec);
}

bool vulkan_available() {
  if (g_vulkan_running) return true;
  static const bool available = [] {
    if (!load_loader()) return false;
    uint32_t version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&version);
    // Any Vulkan: 1.3 renders dynamically, older drivers (CRT Emudriver's 1.1) through render passes.
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = std::min<uint32_t>(version, VK_API_VERSION_1_3);
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; info.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    if (vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS) return false;
    auto destroy = (PFN_vkDestroyInstance)vkGetInstanceProcAddr(instance, "vkDestroyInstance");
    auto enumerate = (PFN_vkEnumeratePhysicalDevices)vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices");
    auto properties = (PFN_vkGetPhysicalDeviceProperties)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties");
    uint32_t count = 0; enumerate(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count); enumerate(instance, &count, devices.data());
    // A Vulkan device that can also map memory: some drivers (Mesa's lavapipe under WSL) report
    // success and return MAP_FAILED, which no renderer can draw with. One device and a 1 MB mapping
    // are tried, then let go.
    auto get = [&](const char* name) { return vkGetInstanceProcAddr(instance, name); };
    auto create_device = (PFN_vkCreateDevice)get("vkCreateDevice");
    auto device_proc = (PFN_vkGetDeviceProcAddr)get("vkGetDeviceProcAddr");
    auto memory_props = (PFN_vkGetPhysicalDeviceMemoryProperties)get("vkGetPhysicalDeviceMemoryProperties");
    bool ok = false;
    for (VkPhysicalDevice d : devices) {
      VkPhysicalDeviceProperties p; properties(d, &p);
      const float priority = 1.0f;
      VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; q.queueCount = 1; q.pQueuePriorities = &priority;
      VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &q;
      VkDevice device = VK_NULL_HANDLE;
      if (create_device(d, &di, nullptr, &device) != VK_SUCCESS) continue;
      auto alloc = (PFN_vkAllocateMemory)device_proc(device, "vkAllocateMemory");
      auto map = (PFN_vkMapMemory)device_proc(device, "vkMapMemory");
      auto free_memory = (PFN_vkFreeMemory)device_proc(device, "vkFreeMemory");
      auto destroy_device = (PFN_vkDestroyDevice)device_proc(device, "vkDestroyDevice");
      VkPhysicalDeviceMemoryProperties mp; memory_props(d, &mp);
      const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      for (uint32_t t = 0; t < mp.memoryTypeCount && !ok; ++t) {
        if ((mp.memoryTypes[t].propertyFlags & want) != want) continue;
        VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, 1u << 20, t};
        VkDeviceMemory memory = VK_NULL_HANDLE; void* ptr = nullptr;
        if (alloc(device, &mi, nullptr, &memory) != VK_SUCCESS) continue;
        ok = map(device, memory, 0, 1u << 20, 0, &ptr) == VK_SUCCESS && ptr && ptr != reinterpret_cast<void*>(~uintptr_t(0));
        free_memory(device, memory, nullptr);
      }
      destroy_device(device, nullptr);
      if (ok) break;
      host::log("vulkan: %s cannot map memory; not offered", p.deviceName);
    }
    destroy(instance, nullptr);
    return ok;
  }();
  return available;
}

void vulkan_set_shader_cache(const std::string& folder) {
  std::lock_guard<std::mutex> lock(g_cache_mutex);
  g_cache_root = folder.empty() ? std::filesystem::path("shadercache") : std::filesystem::u8path(folder);
}

Backend* create_vulkan_backend(const VulkanWindow& window, int client_w, int client_h, const RenderOptions& options) {
  vulkan_set_shader_cache(options.shader_cache);
  try {
    return new VulkanBackend(window, client_w, client_h, options);
  } catch (const std::exception& e) {
    host::log("%s", e.what());
    return nullptr;
  }
}

}  // namespace gx
