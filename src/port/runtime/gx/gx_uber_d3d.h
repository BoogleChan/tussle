#pragma once
// Direct3D 11 and 12: the ubershaders' fxc bytecode (gx_ubershader.h). Compiled once per process on a
// detached background thread (about 2 s for the vertex shader and 7 s for the pixel shader on the dev
// PC) and kept in the shader cache folder, so later starts read it in milliseconds. The file names
// carry a hash of the source, so a changed ubershader is compiled again. Only the pixel variant
// without depth output: draws whose depth comes from a texture wait for their own shaders.
// The thread holds only this shared block (no renderer), so closing a renderer never waits for fxc.
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "gx_ubershader.h"
#include "host.h"

namespace gx {

struct UberBytecode {
  std::atomic<int> state{0};                  // 0 compiling, 1 ready, 2 failed
  Microsoft::WRL::ComPtr<ID3DBlob> vs, ps;    // set before state becomes 1, never changed after
};

inline uint64_t uber_source_hash(const std::string& s) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (unsigned char c : s) h = (h ^ c) * 0x100000001b3ull;
  return h;
}

inline bool uber_load_or_compile(const std::string& dir, const std::string& src, const char* target, const char* name,
                                 Microsoft::WRL::ComPtr<ID3DBlob>& out) {
  char file[96];
  std::snprintf(file, sizeof file, "/%s_%016llX.dxbc", name, (unsigned long long)uber_source_hash(src + target));
  const std::string path = dir + file;
  if (FILE* f = std::fopen(path.c_str(), "rb")) {
    std::fseek(f, 0, SEEK_END); const long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    bool ok = n > 0 && n < (16 << 20) && SUCCEEDED(D3DCreateBlob((SIZE_T)n, &out)) &&
              std::fread(out->GetBufferPointer(), 1, (size_t)n, f) == (size_t)n;
    std::fclose(f);
    if (ok) return true;
    out.Reset();
  }
  Microsoft::WRL::ComPtr<ID3DBlob> err;
  if (FAILED(D3DCompile(src.c_str(), src.size(), name, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err))) {
    host::log("ubershaders: %s failed to compile:\n%s", name, err ? (const char*)err->GetBufferPointer() : "?");
    out.Reset();
    return false;
  }
  const std::string temporary = path + "." + std::to_string(GetCurrentProcessId()) + ".tmp";
  if (FILE* f = std::fopen(temporary.c_str(), "wb")) {
    bool ok = std::fwrite(out->GetBufferPointer(), 1, out->GetBufferSize(), f) == out->GetBufferSize();
    ok = std::fclose(f) == 0 && ok;
    if (!ok || !MoveFileExA(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(temporary.c_str());
  }
  return true;
}

// Started by the first renderer that asks; every later one gets the same block.
inline std::shared_ptr<UberBytecode> uber_bytecode(const std::string& cache_dir) {
  static std::mutex m;
  static std::shared_ptr<UberBytecode> shared;
  std::lock_guard<std::mutex> lock(m);
  if (shared) return shared;
  shared = std::make_shared<UberBytecode>();
  std::thread([b = shared, cache_dir] {
    const ULONGLONG t0 = GetTickCount64();
    Microsoft::WRL::ComPtr<ID3DBlob> vs, ps;
    const bool ok = uber_load_or_compile(cache_dir, uber_vertex_shader(), "vs_5_0", "uber_vs", vs) &&
                    uber_load_or_compile(cache_dir, uber_pixel_shader(false), "ps_5_0", "uber_ps", ps);
    if (ok) { b->vs = vs; b->ps = ps; }
    b->state.store(ok ? 1 : 2, std::memory_order_release);
    host::log("ubershaders: %s in %llu ms", ok ? "ready" : "unavailable (the generic stand-in draws instead)",
              (unsigned long long)(GetTickCount64() - t0));
  }).detach();
  return shared;
}

}  // namespace gx
