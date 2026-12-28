// Checks the ubershaders (runtime/gx/gx_ubershader.*) against the shaders generate_vertex_shader /
// generate_pixel_shader make, for every pipeline recipe given (shadercache recipes.bin files: GX state
// from play, gx_state_recipes.h). Both are compiled the way the Direct3D 11 renderer compiles them
// (vs_5_0/ps_5_0, D3DCompile, level 3) and run on WARP, Direct3D's software renderer, so the result is
// the same on any PC:
//   vertex: random vertices and XF state through both, every output captured (stream output);
//   pixel:  random interpolants, textures and TEV colours through both, every pixel and its depth read.
// Each different VSUid and PSUid is checked once. Exit 0 when everything matched.
//
//   tests/ubershader/build_check.sh <args> from src/port, or by hand from src/port:
//   g++ -std=c++17 -O1 -Iruntime/gx -Iruntime/ppc -Iruntime/host -Iruntime tests/ubershader/ubershader_check.cpp
//       runtime/gx/gx_shader.cpp runtime/gx/gx_ubershader.cpp -ld3d11 -ld3dcompiler_47 -ldxguid -o ubershader_check.exe
//   ubershader_check.exe <recipes.bin or shader cache folder> [...] [--limit N]
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "gx_shader.h"
#include "gx_ubershader.h"

namespace gx {
// The two the shader generator needs from the rest of the renderer (gx_texture.cpp, gx_core.cpp).
uint64_t hash_bytes(const void* data, size_t len) {
  const uint8_t* p = (const uint8_t*)data;
  uint64_t h = 0xcbf29ce484222325ull;
  size_t i = 0;
  for (; i + 8 <= len; i += 8) { uint64_t v; std::memcpy(&v, p + i, 8); h = (h ^ v) * 0x100000001b3ull; h ^= h >> 29; }
  for (; i < len; ++i) { h = (h ^ p[i]) * 0x100000001b3ull; }
  return h;
}
const XfBlock& zero_xf_block() { static const XfBlock zero{}; return zero; }
}  // namespace gx

#include "gx_state_recipes.h"

using namespace gx;

static ID3D11Device* dev;
static ID3D11DeviceContext* ctx;

static ID3DBlob* compile(const std::string& src, const char* target, const char* name) {
  ID3DBlob *code = nullptr, *err = nullptr;
  if (FAILED(D3DCompile(src.data(), src.size(), name, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err))) {
    std::fprintf(stderr, "%s failed to compile:\n%s\n", name, err ? (const char*)err->GetBufferPointer() : "?");
    return nullptr;
  }
  return code;
}

// The renderers' vertex: what the generated vertex shader's inputs are fed from.
struct Vtx {
  float pos[3], nrm[3], col0[4], col1[4], tex[8][2];
  uint32_t bi[4], bi2[4], bi7[4];
};
static const D3D11_INPUT_ELEMENT_DESC kLayout[] = {
  {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vtx, pos), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vtx, nrm), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vtx, col0), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"COLOR", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vtx, col1), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[0]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[1]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 2, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[2]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 3, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[3]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 4, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[4]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 5, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[5]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 6, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[6]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 7, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vtx, tex[7]), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, offsetof(Vtx, bi), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"BLENDINDICES", 1, DXGI_FORMAT_R32G32B32A32_UINT, 0, offsetof(Vtx, bi2), D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"BLENDINDICES", 2, DXGI_FORMAT_R32G32B32A32_UINT, 0, offsetof(Vtx, bi7), D3D11_INPUT_PER_VERTEX_DATA, 0},
};

static ID3D11Buffer* buffer(UINT bind, const void* data, UINT bytes, D3D11_USAGE usage = D3D11_USAGE_DEFAULT, UINT cpu = 0) {
  D3D11_BUFFER_DESC d{}; d.ByteWidth = (bytes + 15) & ~15u; d.BindFlags = bind; d.Usage = usage; d.CPUAccessFlags = cpu;
  std::vector<uint8_t> padded(d.ByteWidth);
  if (data) std::memcpy(padded.data(), data, bytes);
  D3D11_SUBRESOURCE_DATA s{padded.data(), 0, 0};
  ID3D11Buffer* b = nullptr;
  dev->CreateBuffer(&d, data ? &s : nullptr, &b);
  return b;
}

static std::mt19937 rng(1234);
static float frand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }
static int irand(int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); }

// ---- the vertex shader check: both shaders' outputs for the same vertices, through stream output.
static bool same_float(float a, float b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  if (a == b) return true;
  return std::fabs(a - b) <= 1e-5f * std::max(1.0f, std::max(std::fabs(a), std::fabs(b)));
}

struct VsResult { int mismatches = 0; std::string first; };

static std::vector<float> run_vs(ID3DBlob* code, int texgens, bool uber, ID3D11Buffer* vb, int count, ID3D11Buffer* cb0, ID3D11Buffer* cb2) {
  std::vector<D3D11_SO_DECLARATION_ENTRY> so;
  so.push_back({0, "SV_POSITION", 0, 0, 4, 0});
  so.push_back({0, "COLOR", 0, 0, 4, 0});
  so.push_back({0, "COLOR", 1, 0, 4, 0});
  const int slots = uber ? 8 : texgens;
  for (int i = 0; i < slots; ++i) so.push_back({0, "TEXCOORD", (UINT)i, 0, 3, 0});
  so.push_back({0, "TEXCOORD", (UINT)slots, 0, 4, 0});
  const UINT stride = (12 + 3 * slots + 4) * 4;
  ID3D11GeometryShader* gs = nullptr;
  if (FAILED(dev->CreateGeometryShaderWithStreamOutput(code->GetBufferPointer(), code->GetBufferSize(), so.data(), (UINT)so.size(), &stride, 1,
                                                       D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs))) return {};
  ID3D11VertexShader* vs = nullptr;
  dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs);
  ID3D11InputLayout* il = nullptr;
  dev->CreateInputLayout(kLayout, (UINT)(sizeof kLayout / sizeof kLayout[0]), code->GetBufferPointer(), code->GetBufferSize(), &il);
  ID3D11Buffer* sob = buffer(D3D11_BIND_STREAM_OUTPUT, nullptr, stride * count);
  ID3D11Buffer* staging = buffer(0, nullptr, stride * count, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
  UINT off = 0, vstride = sizeof(Vtx);
  ctx->IASetInputLayout(il);
  ctx->IASetVertexBuffers(0, 1, &vb, &vstride, &off);
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  ctx->VSSetShader(vs, nullptr, 0);
  ctx->GSSetShader(gs, nullptr, 0);
  ctx->PSSetShader(nullptr, nullptr, 0);
  ID3D11Buffer* cbs[3] = {cb0, nullptr, cb2};
  ctx->VSSetConstantBuffers(0, 3, cbs);
  ctx->SOSetTargets(1, &sob, &off);
  ctx->Draw(count, 0);
  ID3D11Buffer* none = nullptr;
  ctx->SOSetTargets(1, &none, &off);
  ctx->CopyResource(staging, sob);
  std::vector<float> out((size_t)stride / 4 * count);
  D3D11_MAPPED_SUBRESOURCE m;
  if (SUCCEEDED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &m))) { std::memcpy(out.data(), m.pData, out.size() * 4); ctx->Unmap(staging, 0); }
  ctx->GSSetShader(nullptr, nullptr, 0);
  gs->Release(); vs->Release(); il->Release(); sob->Release(); staging->Release();
  return out;
}

// ---- the pixel shader check: a feeder vertex shader hands both pixel shaders the same interpolants.
static std::string feeder(int texgens, bool uber) {
  const int slots = uber ? 8 : texgens;
  std::string s = "struct I { float4 p : POSITION; float4 c0 : COLOR0; float4 c1 : COLOR1;";
  for (int i = 0; i < 9; ++i) s += " float4 t" + std::to_string(i) + " : TEXCOORD" + std::to_string(i) + ";";
  s += " };\nstruct O { float4 p : SV_Position; float4 c0 : COLOR0; float4 c1 : COLOR1;";
  for (int i = 0; i < slots; ++i) s += " float3 t" + std::to_string(i) + " : TEXCOORD" + std::to_string(i) + ";";
  s += " float4 cp : TEXCOORD" + std::to_string(slots) + "; };\nO main(I i) { O o; o.p = i.p; o.c0 = i.c0; o.c1 = i.c1;";
  for (int k = 0; k < slots; ++k) s += " o.t" + std::to_string(k) + " = i.t" + std::to_string(k) + ".xyz;";
  s += " o.cp = i.t8; return o; }\n";
  return s;
}
struct FVtx { float p[4], c0[4], c1[4], t[9][4]; };
static const D3D11_INPUT_ELEMENT_DESC kFeed[] = {
  {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"COLOR", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 96, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 112, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 128, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 6, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 144, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 7, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 160, D3D11_INPUT_PER_VERTEX_DATA, 0},
  {"TEXCOORD", 8, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 176, D3D11_INPUT_PER_VERTEX_DATA, 0},
};
constexpr int W = 32, H = 32;
static ID3D11Texture2D *rt_tex, *ds_tex, *rt_staging, *ds_staging;
static ID3D11RenderTargetView* rtv;
static ID3D11DepthStencilView* dsv;
static ID3D11DepthStencilState* ds_always;
static ID3D11ShaderResourceView* srv[8];
static ID3D11SamplerState* samplers[8];

static void make_targets() {
  D3D11_TEXTURE2D_DESC d{}; d.Width = W; d.Height = H; d.MipLevels = 1; d.ArraySize = 1; d.SampleDesc.Count = 1;
  d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.BindFlags = D3D11_BIND_RENDER_TARGET;
  dev->CreateTexture2D(&d, nullptr, &rt_tex); dev->CreateRenderTargetView(rt_tex, nullptr, &rtv);
  d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; dev->CreateTexture2D(&d, nullptr, &rt_staging);
  d.Format = DXGI_FORMAT_D32_FLOAT; d.Usage = D3D11_USAGE_DEFAULT; d.CPUAccessFlags = 0; d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
  dev->CreateTexture2D(&d, nullptr, &ds_tex); dev->CreateDepthStencilView(ds_tex, nullptr, &dsv);
  d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; dev->CreateTexture2D(&d, nullptr, &ds_staging);
  D3D11_DEPTH_STENCIL_DESC z{}; z.DepthEnable = TRUE; z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; z.DepthFunc = D3D11_COMPARISON_ALWAYS;
  dev->CreateDepthStencilState(&z, &ds_always);
  for (int i = 0; i < 8; ++i) {
    std::vector<uint8_t> px(16 * 16 * 4);
    for (auto& b : px) b = (uint8_t)irand(0, 255);
    D3D11_TEXTURE2D_DESC t{}; t.Width = 16; t.Height = 16; t.MipLevels = 1; t.ArraySize = 1; t.SampleDesc.Count = 1;
    t.Format = DXGI_FORMAT_R8G8B8A8_UNORM; t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA s{px.data(), 64, 0};
    ID3D11Texture2D* tex; dev->CreateTexture2D(&t, &s, &tex); dev->CreateShaderResourceView(tex, nullptr, &srv[i]);
    D3D11_SAMPLER_DESC sd{}; sd.Filter = (i & 1) ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = (i & 2) ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP; sd.MaxLOD = D3D11_FLOAT32_MAX;
    dev->CreateSamplerState(&sd, &samplers[i]);
  }
}

static bool run_ps(ID3DBlob* feed, ID3DBlob* ps_code, ID3D11Buffer* vb, ID3D11Buffer* cb1, ID3D11Buffer* cb2, std::vector<uint32_t>& color, std::vector<float>& depth) {
  ID3D11VertexShader* vs = nullptr; ID3D11PixelShader* ps = nullptr; ID3D11InputLayout* il = nullptr;
  dev->CreateVertexShader(feed->GetBufferPointer(), feed->GetBufferSize(), nullptr, &vs);
  dev->CreatePixelShader(ps_code->GetBufferPointer(), ps_code->GetBufferSize(), nullptr, &ps);
  dev->CreateInputLayout(kFeed, (UINT)(sizeof kFeed / sizeof kFeed[0]), feed->GetBufferPointer(), feed->GetBufferSize(), &il);
  if (!vs || !ps || !il) return false;
  const float clear[4] = {1.0f, 0.0f, 1.0f, 0.5f};
  ctx->ClearRenderTargetView(rtv, clear);
  ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 0.25f, 0);
  ctx->OMSetRenderTargets(1, &rtv, dsv);
  ctx->OMSetDepthStencilState(ds_always, 0);
  D3D11_VIEWPORT vp{0, 0, (float)W, (float)H, 0, 1}; ctx->RSSetViewports(1, &vp);
  UINT off = 0, stride = sizeof(FVtx);
  ctx->IASetInputLayout(il); ctx->IASetVertexBuffers(0, 1, &vb, &stride, &off);
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0);
  ID3D11Buffer* cbs[3] = {nullptr, cb1, cb2};
  ctx->PSSetConstantBuffers(0, 3, cbs);
  ctx->PSSetShaderResources(0, 8, srv); ctx->PSSetSamplers(0, 8, samplers);
  ctx->Draw(6, 0);
  ctx->CopyResource(rt_staging, rt_tex); ctx->CopyResource(ds_staging, ds_tex);
  color.assign(W * H, 0); depth.assign(W * H, 0);
  D3D11_MAPPED_SUBRESOURCE m;
  if (SUCCEEDED(ctx->Map(rt_staging, 0, D3D11_MAP_READ, 0, &m))) { for (int y = 0; y < H; ++y) std::memcpy(&color[y * W], (uint8_t*)m.pData + y * m.RowPitch, W * 4); ctx->Unmap(rt_staging, 0); }
  if (SUCCEEDED(ctx->Map(ds_staging, 0, D3D11_MAP_READ, 0, &m))) { for (int y = 0; y < H; ++y) std::memcpy(&depth[y * W], (uint8_t*)m.pData + y * m.RowPitch, W * 4); ctx->Unmap(ds_staging, 0); }
  vs->Release(); ps->Release(); il->Release();
  return true;
}

int main(int argc, char** argv) {
  std::vector<state_recipes::Recipe> recipes;
  size_t limit = SIZE_MAX;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--limit") && i + 1 < argc) { limit = std::strtoul(argv[++i], nullptr, 10); continue; }
    if (std::filesystem::is_directory(argv[i])) {
      auto r = state_recipes::read_all(argv[i]);
      recipes.insert(recipes.end(), r.begin(), r.end());
    } else state_recipes::read(argv[i], recipes);
  }
  if (recipes.empty()) { std::fprintf(stderr, "usage: ubershader_check <recipes.bin | shader cache folder> [...] [--limit N]\n"); return 2; }
  D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &fl, 1, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) { std::fprintf(stderr, "no WARP device\n"); return 2; }
  make_targets();

  const DWORD t0 = GetTickCount();
  ID3DBlob* uvs = compile(uber_vertex_shader(), "vs_5_0", "uber_vs");
  const DWORD t1 = GetTickCount();
  ID3DBlob* ups[2] = {compile(uber_pixel_shader(false), "ps_5_0", "uber_ps"), compile(uber_pixel_shader(true), "ps_5_0", "uber_ps_depth")};
  const DWORD t2 = GetTickCount();
  if (!uvs || !ups[0] || !ups[1]) return 1;
  std::printf("ubershaders compiled (fxc, level 3): vertex %lu ms, pixel %lu ms for both variants; sizes %zu / %zu / %zu bytes\n",
              t1 - t0, t2 - t1, uvs->GetBufferSize(), ups[0]->GetBufferSize(), ups[1]->GetBufferSize());
  ID3DBlob* uber_feed = compile(feeder(8, true), "vs_5_0", "feed_uber");

  std::unordered_map<uint64_t, bool> vs_done, ps_done;
  int vs_checked = 0, vs_bad = 0, ps_checked = 0, ps_bad = 0, skipped = 0;
  std::map<int, ID3DBlob*> feeders;
  size_t n = 0;
  for (const auto& r : recipes) {
    if (n++ >= limit) break;
    if ((r.topology != state_recipes::kTriangles && r.topology != state_recipes::kLines) || (r.xf[0x3F] & 15) > 8 || (r.xf[9] & 3) > 2) { ++skipped; continue; }
    DrawCall dc{};
    dc.components = r.components; dc.bp = r.bp; std::memcpy(dc.xf_regs, r.xf, sizeof r.xf);
    dc.primitive = 0x90;
    const VSUid vu = make_vs_uid(dc);
    const PSUid pu = make_ps_uid(dc);
    UberConstants uc; fill_uber_constants(vu, pu, uc);
    ID3D11Buffer* cb2 = buffer(D3D11_BIND_CONSTANT_BUFFER, &uc, sizeof uc);

    // ---- vertex
    if (!vs_done.count(vu.hash())) {
      vs_done[vu.hash()] = true;
      ID3DBlob* sv = compile(generate_vertex_shader(vu), "vs_5_0", "generated_vs");
      if (sv) {
        static XfBlock xf;
        for (float& f : xf.posMatrices) f = frand(-2, 2);
        for (float& f : xf.normalMatrices) f = frand(-1, 1);
        for (float& f : xf.postMatrices) f = frand(-2, 2);
        for (auto& l : xf.lights) { for (auto& b : l) b = (uint8_t)irand(0, 255); float* fl = (float*)(l + 16); for (int k = 0; k < 12; ++k) fl[k] = frand(-3, 3); }
        dc.xfm = &xf;
        dc.matrix_index_a = (uint32_t)irand(0, 0x3FFFFFFF) ; dc.matrix_index_b = (uint32_t)irand(0, 0xFFFFFF);
        // matrix indices: rows of 4 floats, at most 61 so +2 stays in the 64 rows (and 20 for texmatrices' 6 bits of 4-float rows)
        uint32_t a = 0, b = 0;
        for (int k = 0; k < 4; ++k) a |= (uint32_t)irand(0, 20) << (6 * k + 6);
        for (int k = 0; k < 4; ++k) b |= (uint32_t)irand(0, 20) << (6 * k);
        dc.matrix_index_a = a; dc.matrix_index_b = b;
        VSConstants vc; fill_vs_constants(dc, vc, 1);
        ID3D11Buffer* cb0 = buffer(D3D11_BIND_CONSTANT_BUFFER, &vc, sizeof vc);
        constexpr int kVerts = 64;
        std::vector<Vtx> v(kVerts);
        for (auto& x : v) {
          for (float& f : x.pos) f = frand(-50, 50);
          float nl = 0; for (float& f : x.nrm) { f = frand(-1, 1); nl += f * f; } nl = std::sqrt(nl); for (float& f : x.nrm) f /= nl;
          for (float& f : x.col0) f = frand(0, 1);
          for (float& f : x.col1) f = frand(0, 1);
          for (auto& t : x.tex) { t[0] = frand(-4, 4); t[1] = frand(-4, 4); }
          x.bi[0] = 3 * irand(0, 20); for (int k = 1; k < 4; ++k) x.bi[k] = 3 * irand(0, 20);
          for (int k = 0; k < 4; ++k) x.bi2[k] = 3 * irand(0, 20);
          x.bi7[0] = 3 * irand(0, 20); x.bi7[1] = irand(1, 4); x.bi7[2] = x.bi7[3] = 0;
        }
        ID3D11Buffer* vb = buffer(D3D11_BIND_VERTEX_BUFFER, v.data(), (UINT)(v.size() * sizeof(Vtx)));
        const int tg = (int)vu.numTexGens;
        auto a_out = run_vs(sv, tg, false, vb, kVerts, cb0, cb2);
        auto b_out = run_vs(uvs, tg, true, vb, kVerts, cb0, cb2);
        ++vs_checked;
        const int sa = 12 + 3 * tg + 4, sb = 12 + 3 * 8 + 4;
        int bad = 0; std::string first;
        if (a_out.size() != (size_t)sa * kVerts || b_out.size() != (size_t)sb * kVerts) { bad = 1; first = "no stream output"; }
        for (int k = 0; !bad && k < kVerts; ++k) {
          const float* A = &a_out[(size_t)k * sa]; const float* B = &b_out[(size_t)k * sb];
          auto cmp = [&](const char* what, const float* x, const float* y, int c) {
            for (int j = 0; j < c; ++j) if (!same_float(x[j], y[j])) {
              if (!bad++) { char m[160]; std::snprintf(m, sizeof m, "vertex %d %s[%d]: generated %.9g, uber %.9g", k, what, j, x[j], y[j]); first = m; }
            }
          };
          cmp("pos", A, B, 4); cmp("colors_0", A + 4, B + 4, 4); cmp("colors_1", A + 8, B + 8, 4);
          for (int t = 0; t < tg; ++t) cmp("tex", A + 12 + 3 * t, B + 12 + 3 * t, 3);
          cmp("clipPos", A + 12 + 3 * tg, B + 12 + 24, 4);
        }
        if (bad) { ++vs_bad; std::printf("VS %016llx: %d differences; %s\n", (unsigned long long)vu.hash(), bad, first.c_str()); }
        vb->Release(); cb0->Release(); sv->Release();
      }
    }

    // ---- pixel
    if (!ps_done.count(pu.hash())) {
      ps_done[pu.hash()] = true;
      ID3DBlob* sp = compile(generate_pixel_shader(pu), "ps_5_0", "generated_ps");
      if (sp) {
        const int tg = (int)pu.numTexGens;
        if (!feeders.count(tg)) feeders[tg] = compile(feeder(tg, false), "vs_5_0", "feed");
        for (int k = 0; k < 8; ++k) { dc.textures[k].used = true; dc.textures[k].width = 16; dc.textures[k].height = 16; }
        for (auto& c : dc.tev_colors) for (int& x : c) x = irand(-300, 600);
        for (auto& c : dc.tev_kcolors) for (int& x : c) x = irand(0, 255);
        PSConstants pc; fill_ps_constants(dc, pc, 1);
        ID3D11Buffer* cb1 = buffer(D3D11_BIND_CONSTANT_BUFFER, &pc, sizeof pc);
        FVtx corners[4];
        for (auto& c : corners) {
          for (float& f : c.c0) f = frand(0, 1);
          for (float& f : c.c1) f = frand(0, 1);
          for (auto& t : c.t) { t[0] = frand(-1.5f, 1.5f); t[1] = frand(-1.5f, 1.5f); t[2] = frand(0.5f, 2.0f); t[3] = frand(0.5f, 2.0f); }
        }
        const float xy[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (int k = 0; k < 4; ++k) { corners[k].p[0] = xy[k][0]; corners[k].p[1] = xy[k][1]; corners[k].p[2] = frand(0.05f, 0.95f); corners[k].p[3] = 1; }
        FVtx tri[6] = {corners[0], corners[2], corners[1], corners[0], corners[3], corners[2]};
        ID3D11Buffer* vb = buffer(D3D11_BIND_VERTEX_BUFFER, tri, sizeof tri);
        const bool depth_out = uber_needs_depth_out(pu);
        std::vector<uint32_t> ca, cb; std::vector<float> da, db;
        const bool ok = run_ps(feeders[tg], sp, vb, cb1, cb2, ca, da) && run_ps(uber_feed, ups[depth_out], vb, cb1, cb2, cb, db);
        ++ps_checked;
        int bad = 0; std::string first;
        for (int p = 0; ok && p < W * H; ++p) {
          if (ca[p] != cb[p] || da[p] != db[p]) {
            if (!bad++) { char m[200]; std::snprintf(m, sizeof m, "pixel %d,%d: generated %08x depth %.9g, uber %08x depth %.9g", p % W, p / W, ca[p], da[p], cb[p], db[p]); first = m; }
          }
        }
        if (!ok) { bad = 1; first = "did not run"; }
        if (bad) {
          ++ps_bad;
          std::printf("PS %016llx (%u stages, %u indirect): %d of %d pixels differ; %s\n", (unsigned long long)pu.hash(),
                      pu.bp.numtevstages() + 1, pu.bp.numindstages(), bad, W * H, first.c_str());
        }
        vb->Release(); cb1->Release(); sp->Release();
      }
    }
    cb2->Release();
  }
  std::printf("%zu recipes (%d skipped): vertex shaders %d checked, %d differ; pixel shaders %d checked, %d differ\n",
              std::min(recipes.size(), limit), skipped, vs_checked, vs_bad, ps_checked, ps_bad);
  return (vs_bad || ps_bad) ? 1 : 0;
}
