// NVIDIA Reflex through NVAPI, shared by the Direct3D 11 and Direct3D 12 renderers: NvAPI_D3D_SetSleepMode,
// NvAPI_D3D_Sleep and NvAPI_D3D_SetLatencyMarker take the device as IUnknown, an ID3D11Device or an
// ID3D12Device alike. Moved here from gx_d3d11.cpp unchanged (2026-12-20).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>
#include <cstdint>

namespace gx {
// NVIDIA Reflex on Direct3D 11 and 12, through NVAPI (nvapi64.dll, which NVIDIA's driver installs in System32;
// other GPUs have none, and then this is simply off). The function ids, the two structures (packed
// as nvapi.h packs them, 8) and the marker numbers are from NVIDIA's MIT-licensed NVAPI headers
// (github.com/NVIDIA/nvapi: nvapi_interface.h, nvapi.h): NV_SET_SLEEP_MODE_PARAMS_V1 is 44 bytes,
// NV_LATENCY_MARKER_PARAMS_V1 88, checked against nvapi.h when this was written.
namespace nvapi {
struct SleepMode {
  uint32_t version; uint8_t low_latency; uint8_t boost; uint32_t minimum_interval_us;
  uint8_t use_markers; uint8_t use_min_queue_time; uint8_t rsvd[30];
};
struct LatencyMarker { uint32_t version; uint64_t frame_id; int32_t marker; uint64_t rsvd0; uint8_t rsvd[56]; };
static_assert(sizeof(SleepMode) == 44 && sizeof(LatencyMarker) == 88, "NVAPI structure layout");
enum : int32_t { SimulationStart = 0, SimulationEnd = 1, RenderSubmitStart = 2, RenderSubmitEnd = 3, PresentStart = 4, PresentEnd = 5 };
struct Api {
  bool ok = false;
  int (__cdecl* set_sleep_mode)(IUnknown*, SleepMode*) = nullptr;
  int (__cdecl* sleep)(IUnknown*) = nullptr;
  int (__cdecl* set_latency_marker)(IUnknown*, LatencyMarker*) = nullptr;
};
inline const Api& api() {
  static const Api loaded = [] {
    Api a;
    HMODULE dll = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return a;
    using QueryInterface = void* (__cdecl*)(uint32_t);
    auto query = (QueryInterface)(void*)GetProcAddress(dll, "nvapi_QueryInterface");
    if (!query) return a;
    auto initialize = (int (__cdecl*)())query(0x0150e828);                    // NvAPI_Initialize
    if (!initialize || initialize() != 0) return a;
    a.set_sleep_mode = (int (__cdecl*)(IUnknown*, SleepMode*))query(0xac1ca9e0);           // NvAPI_D3D_SetSleepMode
    a.sleep = (int (__cdecl*)(IUnknown*))query(0x852cd1d2);                                  // NvAPI_D3D_Sleep
    a.set_latency_marker = (int (__cdecl*)(IUnknown*, LatencyMarker*))query(0xd9984c05);  // NvAPI_D3D_SetLatencyMarker
    a.ok = a.set_sleep_mode && a.sleep && a.set_latency_marker;
    return a;
  }();
  return loaded;
}
inline SleepMode sleep_mode(int mode) {
  SleepMode m{};
  m.version = (uint32_t)sizeof(SleepMode) | (1u << 16);
  m.low_latency = mode >= 1; m.boost = mode == 2;
  m.minimum_interval_us = 0;   // no frame limit: the host's 60 Hz clock sets the game's speed
  return m;
}
}  // namespace nvapi
}  // namespace gx
