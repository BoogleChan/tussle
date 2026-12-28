// Windows renderer factory. Generic per-instance dispatch lives in gx_backend_dispatch.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "gx_backend.h"
#include "gx_d3d11.h"
#include "gx_d3d12.h"
#include "gx_vulkan.h"
#include "gx_adapter.h"
#include "host.h"
#include "test_env.h"
#include <d3d11.h>
#include <cstdlib>
#include <string>

// Laptops with two GPUs: both vendors' drivers read these from the program file and start it on the
// dedicated GPU. The renderer also asks DXGI for the fastest adapter itself (gx_adapter.h).
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace gx {

// A device with no swapchain, created and dropped once. Everything that decides whether the D3D11
// backend can run at all (driver, feature level 11_0) is decided here, so the settings panel can
// offer the backend only when it would really start.
bool d3d11_available() {
  static const bool available = [] {
    const D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    ID3D11Device* device = nullptr;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, want, 2,
                                   D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (device) device->Release();
    if (FAILED(hr)) host::log("d3d11: no hardware device on this machine (0x%08X)", (unsigned)hr);
    return SUCCEEDED(hr);
  }();
  return available;
}

bool d3d12_available() { return d3d12_usable(); }

namespace {
[[noreturn]] void no_directx11_gpu(void* hwnd) {
  std::string gpu;
  IDXGIFactory1* factory = nullptr;
  if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&factory))) {
    IDXGIAdapter1* adapter = nullptr;
    if (enum_adapter_fastest_first(factory, 0, &adapter) == S_OK) {
      DXGI_ADAPTER_DESC1 desc{};
      if (SUCCEEDED(adapter->GetDesc1(&desc))) {
        char name[128]{};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof name, nullptr, nullptr);
        gpu = name;
      }
      adapter->Release();
    }
    factory->Release();
  }
  if (gpu.empty()) gpu = "this graphics card";
  host::log("graphics: neither Vulkan nor Direct3D 11 starts on %s; the game needs a DirectX 11 graphics card", gpu.c_str());
  host::log_flush();
  if (!host::options.no_gc_adapter) {   // set for hidden and headless runs: a test never waits on a dialog
    const std::string text = "The game cannot draw on " + gpu + ".\n\n"
        "The game needs a graphics card with DirectX 11 (most made since 2010) and its current driver. "
        "If this PC has another graphics card, update its driver and start the game again.";
    MessageBoxA((HWND)hwnd, text.c_str(), "Melee", MB_OK | MB_ICONERROR);
  }
  host::end_process(1);
}
}  // namespace

// Vulkan or Direct3D 12 first when chosen; Direct3D 11 when it is chosen or when either does not start.
Backend* create_render_backend(void* hwnd, int client_w, int client_h, const RenderOptions& options) {
  if (options.api == RenderApi::Vulkan) {
    VulkanWindow window;
    window.window = hwnd;
    window.drawable_size = [hwnd](int* w, int* h) {
      RECT r{}; GetClientRect((HWND)hwnd, &r);
      *w = r.right - r.left; *h = r.bottom - r.top;
    };
    if (Backend* backend = create_vulkan_backend(window, client_w, client_h, options)) return backend;
    host::log("vulkan: did not start; falling back to Direct3D 11");
  }
  if (options.api == RenderApi::D3D12) {
    if (d3d12_usable()) {
      if (Backend* backend = create_d3d12_backend(hwnd, client_w, client_h, options)) return backend;
      host::log("d3d12: did not start; falling back to Direct3D 11");
    } else host::log("d3d12: not usable on this system; starting on Direct3D 11");
  }
  if (Backend* backend = create_d3d11_backend(hwnd, client_w, client_h, options)) return backend;
  no_directx11_gpu(hwnd);
}

}  // namespace gx
