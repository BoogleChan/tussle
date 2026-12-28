// SPDX-License-Identifier: GPL-2.0-or-later
// Phillip's AI on a port (phillip_ai.h). The policy loading, input packing, action feedback and
// controller decoding are melee-unlocked's (upstream port/runtime/hle/phillip_ai.cpp), which follow
// slippi-ai's onnx_policies.py (format version 1). What changes here is where the game state comes
// from (Slippi's recording events instead of a Source Port shim) and where the answer goes (the
// port's controller, read by PADRead).
#include "phillip_ai.h"

#include "host.h"
#include "phillip_models.h"
#include "phillip_randall.h"
#include "ppc.h"
#include "slippi_online.h"
#include "slippi_playback.h"
#include "preview_scene.h"

#include <nlohmann/json.hpp>
#include <onnxruntime_c_api.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <limits.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace phillip_ai {
namespace {

using json = nlohmann::json;
bool has(const json& j, const char* key) { return j.is_object() && j.find(key) != j.end(); }

// ---- onnxruntime, loaded from beside the game the first time Phillip plays ------------------------
const OrtApi* g_ort = nullptr;
OrtEnv* g_env = nullptr;
int g_runtime = 0;   // 0 not tried, 1 ready, -1 missing
std::string g_runtime_status = "not loaded yet";
std::mutex g_runtime_mutex;

std::string exe_dir() {
#ifdef _WIN32
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  return std::filesystem::path(exe).parent_path().u8string() + "/";
#else
  char exe[PATH_MAX] = {};
  const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  return n > 0 ? std::filesystem::path(std::string(exe, (size_t)n)).parent_path().u8string() + "/" : std::string("./");
#endif
}

bool cpu_has_avx() {
#ifdef _WIN32
  return IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE) != FALSE;
#else
  return __builtin_cpu_supports("avx");
#endif
}

bool runtime_ready() {
  std::lock_guard<std::mutex> lk(g_runtime_mutex);
  if (g_runtime) return g_runtime == 1;
  g_runtime = -1;
#ifdef _WIN32
  // The full path: Windows has its own, older onnxruntime.dll in System32 for Windows ML.
  const std::string path = exe_dir() + "onnxruntime.dll";
  HMODULE dll = LoadLibraryExW(std::filesystem::u8path(path).wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  using GetBase = const OrtApiBase*(ORT_API_CALL*)();
  GetBase get_base = dll ? reinterpret_cast<GetBase>(GetProcAddress(dll, "OrtGetApiBase")) : nullptr;
#else
  const std::string path = exe_dir() + "libonnxruntime.so";
  void* dll = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  using GetBase = const OrtApiBase* (*)();
  GetBase get_base = dll ? reinterpret_cast<GetBase>(dlsym(dll, "OrtGetApiBase")) : nullptr;
#endif
  if (!get_base) {
    g_runtime_status = "onnxruntime.dll is not beside the game (build_game.bat fetches it)";
    host::log("phillip: %s not found", path.c_str());
    return false;
  }
  const OrtApiBase* base = get_base();
  g_ort = base ? base->GetApi(ORT_API_VERSION) : nullptr;
  if (!g_ort) {
    g_runtime_status = std::string("onnxruntime.dll is too old (") + (base ? base->GetVersionString() : "?") + ")";
    host::log("phillip: onnxruntime %s cannot serve API %d", base ? base->GetVersionString() : "?", ORT_API_VERSION);
    return false;
  }
  if (OrtStatus* s = g_ort->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "melee-phillip", &g_env)) {
    g_runtime_status = std::string("onnxruntime: ") + g_ort->GetErrorMessage(s);
    host::log("phillip: %s", g_runtime_status.c_str());
    g_ort->ReleaseStatus(s);
    return false;
  }
  g_runtime_status = std::string("onnxruntime ") + base->GetVersionString();
  host::log("phillip: onnxruntime %s ready%s", base->GetVersionString(), cpu_has_avx() ? "" : " (no AVX: steps may be too slow)");
  g_runtime = 1;
  return true;
}

bool ok(OrtStatus* st, const char* what) {
  if (!st) return true;
  host::log("phillip: %s: %s", what, g_ort->GetErrorMessage(st));
  g_ort->ReleaseStatus(st);
  return false;
}

// The controller the policy holds (sticks and the analog shoulder in the game's [-1, 1] and [0, 1]).
struct Act {
  float lx = 0, ly = 0, cx = 0, cy = 0, l = 0, r = 0;
  unsigned buttons = 0;   // GameCube PAD bits
};

// ---- one loaded policy ---------------------------------------------------------------------------
struct Leaf { int pack = -1; size_t offset = 0, size = 0; };
struct PackSpec { std::string name; ONNXTensorElementDataType type{}; size_t width = 0, elem = 0; bool fed = false; };

// slippi-ai's custom_v1 stick buckets (action_space/custom_v1.py): radius 0 plus log-spaced radii in
// raw [-80, 80] units, each radius with its own number of evenly spaced angles from -pi.
struct Polar {
  std::vector<float> radius, angle;   // by label
  int labels = 0;
  bool build(const json& cfg) {
    const int n_radius = cfg.at("n_radius_buckets").get<int>();
    std::vector<int> n_angle = {1};
    for (const json& a : cfg.at("n_angle_buckets")) n_angle.push_back(a.get<int>());
    if (n_radius <= 0 || (int)n_angle.size() != n_radius + 1) return false;
    std::vector<float> radii = {0.f};
    const double lo = std::log(23.0), hi = std::log(80.0);
    for (int i = 0; i < n_radius; ++i)
      radii.push_back((float)std::exp(n_radius == 1 ? lo : lo + (hi - lo) * i / (n_radius - 1)));
    for (size_t r = 0; r < n_angle.size(); ++r)
      for (int k = 0; k < n_angle[r]; ++k) {
        radius.push_back(radii[r]);
        angle.push_back((float)((double)k / n_angle[r] * 2.0 * 3.14159265358979323846 - 3.14159265358979323846));
      }
    labels = (int)radius.size();
    return labels > 0 && labels < 4096;
  }
  // The stick in the game's [-1, 1] (raw / 80).
  void decode(int label, float& x, float& y) const {
    label = std::clamp(label, 0, labels - 1);
    const float rx = radius[(size_t)label] * std::cos(angle[(size_t)label]);
    const float ry = radius[(size_t)label] * std::sin(angle[(size_t)label]);
    x = std::clamp(((rx + 80.f) / 160.f) * 2.f - 1.f, -1.f, 1.f);
    y = std::clamp(((ry + 80.f) / 160.f) * 2.f - 1.f, -1.f, 1.f);
  }
};

struct Policy {
  OrtSession* session = nullptr;
  int delay = 0, axis = 32, shoulder = 10;
  bool custom = false;          // custom_v1 controller (Phillip's newest policies)
  Polar main_stick, c_stick;
  int mask_window = 0;          // the opponent's tech starts look alike for this many frames
  bool heavy = false;
  double rating = 0;
  std::vector<PackSpec> in, out;
  std::map<std::string, Leaf> in_leaf, out_leaf;
  std::vector<std::pair<std::string, std::vector<double>>> initial;   // prev_state.* starting values
  std::vector<std::string> noise;                                      // noise.* inputs
  std::vector<std::pair<std::string, std::string>> feedback;          // output leaf -> input leaf
  std::map<std::string, int> names;   // name_map: the players it can play like, by code
  std::string trained_as;             // agent_config.name (a reinforcement-learned policy's own player)
};

std::mutex g_policy_mutex;
std::map<std::string, std::unique_ptr<Policy>> g_policies;   // by file; never unloaded while running

ONNXTensorElementDataType dtype_of(const std::string& pack, size_t& elem) {
  const std::string t = pack.substr(pack.find('.') + 1);
  if (t == "float32") { elem = 4; return ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT; }
  if (t == "int32") { elem = 4; return ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32; }
  if (t == "bool") { elem = 1; return ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL; }
  if (t == "uint8") { elem = 1; return ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8; }
  if (t == "int64") { elem = 8; return ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64; }
  elem = 0;
  return ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
}

bool read_layout(const json& layout, std::vector<PackSpec>& packs, std::map<std::string, Leaf>& leaves) {
  if (!layout.is_object()) return false;
  for (auto it = layout.begin(); it != layout.end(); ++it) {
    PackSpec p;
    p.name = it.key();
    p.type = dtype_of(p.name, p.elem);
    if (!p.elem || !it.value().is_array()) return false;
    for (const json& l : it.value()) {
      Leaf leaf;
      leaf.pack = (int)packs.size();
      leaf.offset = l.value("offset", (size_t)0);
      leaf.size = l.value("size", (size_t)0);
      p.width = std::max(p.width, leaf.offset + leaf.size);
      leaves[l.value("name", std::string())] = leaf;
    }
    if (!p.width || p.width > (1u << 20)) return false;
    packs.push_back(p);
  }
  return true;
}

void flatten(const json& v, std::vector<double>& out) {
  if (v.is_array()) for (const json& x : v) flatten(x, out);
  else if (v.is_number()) out.push_back(v.get<double>());
  else if (v.is_boolean()) out.push_back(v.get<bool>() ? 1.0 : 0.0);
}

// Only what this runtime builds is accepted: a policy that needs items, Randall, the Fountain's
// platforms, Nana, speeds, controller history, masked animations or frame skipping is refused rather
// than fed zeros it never saw in training.
bool supported(const json& m, std::string& why) {
  try {
    if (m.at("format_version") != 1) { why = "format"; return false; }
    if (m.at("batch_size") != 1) { why = "batch size"; return false; }
    const std::string controller = m.at("controller").at("type").get<std::string>();
    if (controller != "default" && controller != "custom_v1") { why = "controller encoding"; return false; }
    const json& cfg = m.at("config");
    const json& e = cfg.at("embed");
    const std::string items = e.at("items").value("type", std::string("skip"));
    if (items != "skip" && items != "flat") { why = "items"; return false; }
    const json& p = e.at("player");
    if (p.value("with_speeds", false) || p.value("with_controller", false)) { why = "player fields"; return false; }
    if (has(cfg, "observation")) {
      const json& o = cfg["observation"];
      if (has(o, "frame_skip") && o["frame_skip"].value("skip", 0) != 0) { why = "observation skip"; return false; }
    }
    if (cfg.at("policy").value("frame_skip", 1) != 1) { why = "frame skip"; return false; }
    return true;
  } catch (const json::exception&) {
    why = "metadata";
    return false;
  }
}

const Policy* load_policy(const std::string& path) {
  const std::string& file = path;
  std::lock_guard<std::mutex> lk(g_policy_mutex);
  auto found = g_policies.find(file);
  if (found != g_policies.end()) return found->second.get();
  std::unique_ptr<Policy> pol;
  const double t0 = host::now_seconds();
  OrtSessionOptions* opt = nullptr;
  OrtSession* session = nullptr;
  // A large policy gets a second thread: 13 ms a step on one became 10 ms on two.
  std::error_code size_ec;
  const auto bytes = std::filesystem::file_size(std::filesystem::u8path(path), size_ec);
  const bool large = !size_ec && bytes > 50u * 1024u * 1024u;
  const int large_threads = (int)std::clamp(std::thread::hardware_concurrency() / 4u, 2u, 4u);
  // Without AVX every policy gets the large policies' threads: the SSE kernels need the help.
  const bool more_threads = large || !cpu_has_avx();
  bool good = ok(g_ort->CreateSessionOptions(&opt), "session options") &&
              ok(g_ort->SetIntraOpNumThreads(opt, more_threads ? large_threads : 1), "threads") && ok(g_ort->SetInterOpNumThreads(opt, 1), "threads") &&
              ok(g_ort->SetSessionGraphOptimizationLevel(opt, ORT_ENABLE_ALL), "optimization");
#ifdef _WIN32
  std::wstring wpath(path.size() + 1, L'\0');
  wpath.resize((size_t)MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wpath.data(), (int)wpath.size()) - 1);
  good = good && ok(g_ort->CreateSession(g_env, wpath.c_str(), opt, &session), path.c_str());
#else
  good = good && ok(g_ort->CreateSession(g_env, path.c_str(), opt, &session), path.c_str());
#endif
  if (opt) g_ort->ReleaseSessionOptions(opt);
  OrtAllocator* alloc = nullptr;
  json meta;
  if (good) {
    OrtModelMetadata* md = nullptr;
    char* text = nullptr;
    good = ok(g_ort->GetAllocatorWithDefaultOptions(&alloc), "allocator") &&
           ok(g_ort->SessionGetModelMetadata(session, &md), "metadata") &&
           ok(g_ort->ModelMetadataLookupCustomMetadataMap(md, alloc, "slippi_ai", &text), "metadata");
    if (good && text) meta = json::parse(text, nullptr, false);
    if (text) alloc->Free(alloc, text);
    if (md) g_ort->ReleaseModelMetadata(md);
  }
  std::string why;
  if (good && !supported(meta, why)) {
    host::log("phillip: %s is not supported (%s)", file.c_str(), why.c_str());
    good = false;
  }
  if (good) {
    pol = std::make_unique<Policy>();
    pol->session = session;
    try {
      pol->delay = meta.at("config").at("policy").at("delay").get<int>();
      pol->axis = meta.at("controller").at("default").at("axis_spacing").get<int>();
      pol->shoulder = meta.at("controller").at("default").at("shoulder_spacing").get<int>();
      pol->heavy = large;
      pol->custom = meta.at("controller").at("type") == "custom_v1";
      if (pol->custom)
        good = pol->main_stick.build(meta.at("controller").at("custom_v1").at("main_stick_config")) &&
               pol->c_stick.build(meta.at("controller").at("custom_v1").at("c_stick_config"));
      const json& cfg = meta.at("config");
      if (has(cfg, "observation") && has(cfg["observation"], "animation") && cfg["observation"]["animation"].value("mask", false))
        pol->mask_window = cfg["observation"]["animation"].value("tech_mask_window", 7);
      if (has(meta, "agent_config") && meta["agent_config"].is_object()) {
        pol->rating = meta["agent_config"].value("rating", 0.0);
        if (has(meta["agent_config"], "name")) {
          const json& n = meta["agent_config"]["name"];
          if (n.is_string()) pol->trained_as = n.get<std::string>();
          else if (n.is_array() && !n.empty() && n[0].is_string()) pol->trained_as = n[0].get<std::string>();
        }
      }
      if (has(meta, "name_map") && meta["name_map"].is_object())
        for (auto it = meta["name_map"].begin(); it != meta["name_map"].end(); ++it)
          if (it.value().is_number_integer()) pol->names[it.key()] = it.value().get<int>();
      good = read_layout(meta.at("inputs"), pol->in, pol->in_leaf) && read_layout(meta.at("outputs"), pol->out, pol->out_leaf);
      for (auto it = meta.at("initial_state").begin(); good && it != meta.at("initial_state").end(); ++it) {
        std::vector<double> v;
        flatten(it.value().at("value"), v);
        pol->initial.emplace_back(it.key(), std::move(v));
      }
    } catch (const json::exception&) {
      good = false;
    }
    good = good && pol->delay > 0 && pol->delay <= 60 && pol->axis > 0 && pol->shoulder > 0;
    for (const auto& [name, leaf] : pol->in_leaf) if (name.rfind("noise.", 0) == 0) pol->noise.push_back(name);
    for (const auto& [name, leaf] : pol->out_leaf)
      if (name.rfind("state.", 0) == 0 || name.rfind("actions.", 0) == 0) {
        const std::string target = "prev_" + name;
        auto in = pol->in_leaf.find(target);
        if (in != pol->in_leaf.end() && in->second.size == leaf.size) pol->feedback.emplace_back(name, target);
      }
    // The graph may have pruned dead packed inputs: feed only the ones it still has.
    size_t count = 0;
    good = good && ok(g_ort->SessionGetInputCount(session, &count), "inputs");
    for (size_t i = 0; good && i < count; ++i) {
      char* name = nullptr;
      if (!ok(g_ort->SessionGetInputName(session, i, alloc, &name), "input name")) { good = false; break; }
      for (PackSpec& p : pol->in) if (p.name == name) p.fed = true;
      alloc->Free(alloc, name);
    }
    static const char* const kDefault[] = {"actions.0.main_stick.x", "actions.0.main_stick.y", "actions.0.c_stick.x",
                                           "actions.0.c_stick.y", "actions.0.shoulder", "actions.0.buttons.A"};
    static const char* const kCustom[] = {"actions.0.buttons", "actions.0.main_stick"};
    if (good && pol->custom) {
      for (const char* need : kCustom)
        if (!pol->out_leaf.count(need)) { host::log("phillip: %s has no %s", file.c_str(), need); good = false; }
    } else if (good) {
      for (const char* need : kDefault)
        if (!pol->out_leaf.count(need)) { host::log("phillip: %s has no %s", file.c_str(), need); good = false; }
    }
  }
  if (!good) {
    if (session) g_ort->ReleaseSession(session);
    g_policies[file] = nullptr;   // do not retry every frame
    host::log("phillip: %s could not be loaded", file.c_str());
    return nullptr;
  }
  host::log("phillip: %s loaded in %.2f s (delay %d frames%s)", file.c_str(), host::now_seconds() - t0, pol->delay,
            pol->custom ? ", items, Randall, Fountain, Nana" : "");
  return (g_policies[file] = std::move(pol)).get();
}

// ---- the step: what the game saw -> the policy -> the controller it holds `delay` frames later ----
struct Buffers { std::vector<std::vector<uint8_t>> in, out; };

void put(const Policy& p, Buffers& b, const std::string& name, double v, size_t index = 0) {
  auto it = p.in_leaf.find(name);
  if (it == p.in_leaf.end() || index >= it->second.size) return;
  const PackSpec& pack = p.in[(size_t)it->second.pack];
  uint8_t* at = b.in[(size_t)it->second.pack].data() + (it->second.offset + index) * pack.elem;
  switch (pack.type) {
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: { const float f = (float)v; std::memcpy(at, &f, 4); break; }
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32: { const int32_t i = (int32_t)std::lround(v); std::memcpy(at, &i, 4); break; }
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: { const int64_t i = (int64_t)std::llround(v); std::memcpy(at, &i, 8); break; }
    default: *at = (uint8_t)(v != 0 ? 1 : 0); break;   // bool, uint8
  }
}

double get(const Policy& p, const Buffers& b, const std::string& name) {
  auto it = p.out_leaf.find(name);
  if (it == p.out_leaf.end()) return 0;
  const PackSpec& pack = p.out[(size_t)it->second.pack];
  const uint8_t* at = b.out[(size_t)it->second.pack].data() + it->second.offset * pack.elem;
  switch (pack.type) {
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: { float f; std::memcpy(&f, at, 4); return f; }
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32: { int32_t i; std::memcpy(&i, at, 4); return i; }
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: { int64_t i; std::memcpy(&i, at, 8); return (double)i; }
    default: return *at;
  }
}

void start(const Policy& p, Buffers& b) {
  b.in.assign(p.in.size(), {});
  b.out.assign(p.out.size(), {});
  for (size_t i = 0; i < p.in.size(); ++i) b.in[i].assign(p.in[i].width * p.in[i].elem, 0);
  for (size_t i = 0; i < p.out.size(); ++i) b.out[i].assign(p.out[i].width * p.out[i].elem, 0);
  for (const auto& [name, values] : p.initial)
    for (size_t k = 0; k < values.size(); ++k) put(p, b, name, values[k], k);
}

// The Slippi stage id the game sends -> libmelee's Stage enum, which the policies saw.
int libmelee_stage(int slippi) {
  switch (slippi) {
    case 2: return 0x08;    // Fountain of Dreams
    case 3: return 0x12;    // Pokemon Stadium
    case 8: return 0x06;    // Yoshi's Story
    case 28: return 0x1A;   // Dream Land
    case 31: return 0x18;   // Battlefield
    case 32: return 0x19;   // Final Destination
    default: return 0;
  }
}
bool run(const Policy& p, Buffers& b) {
  OrtMemoryInfo* mem = nullptr;
  if (!ok(g_ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem), "memory")) return false;
  std::vector<OrtValue*> ins, outs(p.out.size(), nullptr);
  std::vector<const char*> in_names, out_names;
  bool good = true;
  for (size_t i = 0; i < p.in.size() && good; ++i) {
    if (!p.in[i].fed) continue;
    const int64_t shape[2] = {1, (int64_t)p.in[i].width};
    OrtValue* v = nullptr;
    good = ok(g_ort->CreateTensorWithDataAsOrtValue(mem, b.in[i].data(), b.in[i].size(), shape, 2, p.in[i].type, &v), "input");
    if (good) { ins.push_back(v); in_names.push_back(p.in[i].name.c_str()); }
  }
  for (const PackSpec& s : p.out) out_names.push_back(s.name.c_str());
  good = good && ok(g_ort->Run(p.session, nullptr, in_names.data(), ins.data(), ins.size(), out_names.data(), outs.size(), outs.data()), "step");
  for (size_t i = 0; i < outs.size() && good; ++i) {
    void* data = nullptr;
    good = ok(g_ort->GetTensorMutableData(outs[i], &data), "output");
    if (good) std::memcpy(b.out[i].data(), data, b.out[i].size());
  }
  for (OrtValue* v : ins) g_ort->ReleaseValue(v);
  for (OrtValue* v : outs) if (v) g_ort->ReleaseValue(v);
  g_ort->ReleaseMemoryInfo(mem);
  if (!good) return false;
  // Its own sampled controller and recurrent state go back in as the next step's history.
  for (const auto& [from, to] : p.feedback) {
    const Leaf& src = p.out_leaf.at(from);
    for (size_t k = 0; k < src.size; ++k) {
      const PackSpec& pk = p.out[(size_t)src.pack];
      const uint8_t* at = b.out[(size_t)src.pack].data() + (src.offset + k) * pk.elem;
      double v;
      switch (pk.type) {
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: { float f; std::memcpy(&f, at, 4); v = f; break; }
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32: { int32_t i; std::memcpy(&i, at, 4); v = i; break; }
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: { int64_t i; std::memcpy(&i, at, 8); v = (double)i; break; }
        default: v = *at; break;
      }
      put(p, b, to, v, k);
    }
  }
  return true;
}
Act decode(const Policy& p, const Buffers& b) {
  Act a{};
  if (p.custom) {
    // custom_v1: the buttons label is b, x/y, l/r, z-a-shoulder (7) and the c-stick, most significant
    // first; the main stick has its own label.
    p.main_stick.decode((int)get(p, b, "actions.0.main_stick"), a.lx, a.ly);
    int label = (int)get(p, b, "actions.0.buttons");
    const int c = label % p.c_stick.labels; label /= p.c_stick.labels;
    const int zas = label % 7; label /= 7;
    const bool lr = (label % 2) != 0; label /= 2;
    const bool xy = (label % 2) != 0; label /= 2;
    const bool bb = (label % 2) != 0;
    p.c_stick.decode(c, a.cx, a.cy);
    static const float kShoulder[3] = {0.f, 0.35f, 1.f};
    const bool z = zas == 6;
    const bool aa = z || zas / 3 != 0;
    a.l = z ? kShoulder[1] : kShoulder[zas % 3];
    if (aa) a.buttons |= 0x0100;
    if (bb) a.buttons |= 0x0200;
    if (xy) a.buttons |= 0x0800;
    if (z) a.buttons |= 0x0010;
    if (lr) { a.buttons |= 0x0040; a.l = 1.f; }
    return a;
  }
  const auto axis = [&](const char* n) {
    return (float)std::clamp(get(p, b, n) / p.axis * 2.0 - 1.0, -1.0, 1.0);
  };
  a.lx = axis("actions.0.main_stick.x");
  a.ly = axis("actions.0.main_stick.y");
  a.cx = axis("actions.0.c_stick.x");
  a.cy = axis("actions.0.c_stick.y");
  // libmelee presses the analog shoulder on L; the digital L and R are their own buttons.
  a.l = (float)std::clamp(get(p, b, "actions.0.shoulder") / p.shoulder, 0.0, 1.0);
  static const struct { const char* name; unsigned bit; } kButtons[] = {
      {"actions.0.buttons.A", 0x0100}, {"actions.0.buttons.B", 0x0200}, {"actions.0.buttons.X", 0x0400},
      {"actions.0.buttons.Y", 0x0800}, {"actions.0.buttons.Z", 0x0010}, {"actions.0.buttons.L", 0x0040},
      {"actions.0.buttons.R", 0x0020}, {"actions.0.buttons.D_UP", 0x0008}};
  for (const auto& k : kButtons) if (get(p, b, k.name) != 0) a.buttons |= k.bit;
  if (a.buttons & 0x0040) a.l = 1.f;
  if (a.buttons & 0x0020) a.r = 1.f;
  return a;
}
// ---- what the policy sees: one frame of Slippi's recording ----------------------------------------
// A fighter as the post-frame update (0x38) has it after a frame.
struct Fighter {
  bool valid = false;
  int kind = 0;           // internal character id
  int action = 0;         // action state
  float x = 0, y = 0, facing = 0, percent = 0, shield = 0;
  bool airborne = false;
  int jumps = 0;
  int hurtbox = 0;        // 0 vulnerable, else invulnerable or intangible
};
// An item as the item update (0x3B) has it.
struct Item {
  uint16_t kind = 0;
  uint8_t state = 0;
  uint32_t spawn = 0;
  float x = 0, y = 0;
};
constexpr int kItems = 15;
struct Obs {
  int32_t frame = 0;      // Slippi's frame number (-123 on the first)
  int stage = 0;          // Slippi stage id
  Fighter self, opp, self_nana, opp_nana;
  float fod_left = 0, fod_right = 0;
  int item_count = 0;
  Item items[kItems];
};

// What the policy's observation keeps between steps: the item slots (slippi-ai's ItemAssigner: an
// item keeps its slot while it lives, a freed slot is the next one used) and the opponent's tech
// animation mask (observations.py AnimationFilter, fast mode).
struct Memory {
  std::map<uint32_t, int> item_slot;
  std::vector<int> free_slots;
  int prev_action = 0, same_frames = 0;
  void reset() {
    item_slot.clear();
    free_slots.clear();
    for (int i = kItems - 1; i >= 0; --i) free_slots.push_back(i);
    prev_action = 0;
    same_frames = 0;
  }
};

void put_fighter(const Policy& p, Buffers& b, const std::string& pre, const Fighter& f, int action) {
  put(p, b, pre + "x", f.x);
  put(p, b, pre + "y", f.y);
  put(p, b, pre + "facing", f.facing > 0 ? 1 : 0);
  put(p, b, pre + "percent", std::max(0.0, std::floor((double)f.percent)));
  put(p, b, pre + "shield_strength", f.shield);
  put(p, b, pre + "on_ground", f.airborne ? 0 : 1);
  put(p, b, pre + "jumps_left", std::max(0, f.jumps));
  put(p, b, pre + "action", action);
  put(p, b, pre + "character", f.kind);
  put(p, b, pre + "invulnerable", f.hurtbox != 0 ? 1 : 0);
}

void observe(const Policy& p, Buffers& b, const Obs& o, int name_code, bool reset, std::mt19937& rng, Memory& mem) {
  if (reset) mem.reset();
  // The opponent's neutral, forward and backward tech start the same: for its first frames the policy
  // sees every one of them as a neutral tech, as in its training.
  int opp_action = o.opp.action;
  if (p.mask_window > 0) {
    if (opp_action == mem.prev_action) ++mem.same_frames;
    else { mem.same_frames = 0; mem.prev_action = opp_action; }
    if (opp_action >= 0xC7 && opp_action <= 0xC9 && mem.same_frames < p.mask_window) opp_action = 0xC7;
  }
  put_fighter(p, b, "game.p0.", o.self, o.self.action);
  put_fighter(p, b, "game.p1.", o.opp, opp_action);
  const struct { const char* pre; const Fighter* f; } nanas[2] = {{"game.p0.nana.", &o.self_nana}, {"game.p1.nana.", &o.opp_nana}};
  for (const auto& n : nanas) {
    static const Fighter zero{};
    const bool on = n.f->valid;
    put_fighter(p, b, n.pre, on ? *n.f : zero, on ? n.f->action : 0);
    put(p, b, std::string(n.pre) + "exists", on ? 1 : 0);
    if (!on) { put(p, b, std::string(n.pre) + "facing", 0); put(p, b, std::string(n.pre) + "on_ground", 0); }
  }
  const int stage = libmelee_stage(o.stage);
  put(p, b, "game.stage", stage);
  // Randall (Yoshi's Story) where libmelee puts it on this Slippi frame; the Fountain's platforms.
  const int cycle = ((o.frame % 1200) + 1200) % 1200;
  put(p, b, "game.randall.x", stage == 0x06 ? kRandall[cycle][0] : 0.0);
  put(p, b, "game.randall.y", stage == 0x06 ? kRandall[cycle][1] : 0.0);
  put(p, b, "game.fod_platforms.left", stage == 0x08 ? o.fod_left : 0.0);
  put(p, b, "game.fod_platforms.right", stage == 0x08 ? o.fod_right : 0.0);
  // Items, each in the slot it took when it appeared.
  {
    const int count = std::min(o.item_count, kItems);
    std::set<uint32_t> alive;
    for (int i = 0; i < count; ++i) alive.insert(o.items[i].spawn);
    for (auto it = mem.item_slot.begin(); it != mem.item_slot.end();) {
      if (!alive.count(it->first)) { mem.free_slots.push_back(it->second); it = mem.item_slot.erase(it); }
      else ++it;
    }
    bool used[kItems] = {};
    for (int i = 0; i < count; ++i) {
      const Item& item = o.items[i];
      auto found = mem.item_slot.find(item.spawn);
      int slot;
      if (found != mem.item_slot.end()) slot = found->second;
      else if (!mem.free_slots.empty()) { slot = mem.free_slots.back(); mem.free_slots.pop_back(); mem.item_slot[item.spawn] = slot; }
      else continue;
      used[slot] = true;
      const std::string pre = "game.items.item_" + std::to_string(slot) + ".";
      put(p, b, pre + "exists", 1);
      put(p, b, pre + "type", item.kind);
      put(p, b, pre + "state", item.state);
      put(p, b, pre + "x", item.x);
      put(p, b, pre + "y", item.y);
    }
    for (int slot = 0; slot < kItems; ++slot) {
      if (used[slot]) continue;
      const std::string pre = "game.items.item_" + std::to_string(slot) + ".";
      for (const char* f : {"exists", "type", "state", "x", "y"}) put(p, b, pre + f, 0);
    }
  }
  put(p, b, "name", name_code);
  put(p, b, "needs_reset", reset ? 1 : 0);
  put(p, b, "temperature", 1.0);
  put(p, b, "rating", p.rating);
  // The policy samples its controller from these uniform numbers.
  std::uniform_real_distribution<float> u(0.f, 1.f);
  for (const std::string& n : p.noise) {
    const Leaf& l = p.in_leaf.at(n);
    for (size_t k = 0; k < l.size; ++k) put(p, b, n, u(rng), k);
  }
}


// The name code to condition the policy on: the chosen name (any spelling of it), else the player a
// reinforcement-learned policy was trained as, else the lowest code it knows.
int name_code(const Policy& p, const std::string& wanted) {
  auto lower = [](std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; };
  if (!wanted.empty()) {
    const std::string w = lower(wanted);
    for (const auto& [n, code] : p.names) if (lower(n) == w) return code;
  }
  if (!p.trained_as.empty()) {
    auto it = p.names.find(p.trained_as);
    if (it != p.names.end()) return it->second;
  }
  int best = 0;
  bool any = false;
  for (const auto& [n, code] : p.names) if (!any || code < best) { best = code; any = true; }
  return best;
}

// ---- the workers: each steps its port's policy in frame order -----------------------------------------
struct Job {
  uint64_t generation = 0;
  bool load = false;      // only load the policy (the match is starting)
  bool reset = false;     // the first step of a match, or after a jump
  Obs obs;
};

struct Worker {
  std::mutex m;
  std::condition_variable cv;
  std::deque<Job> jobs;
  std::map<int32_t, Act> answers;   // by the frame stepped
  std::thread thread;
  bool stop = false;
  uint64_t generation = 0;
  int port = 0;                     // the player slot it plays (for the log)
  std::string path, name;           // the match's policy file and "plays like" name (under m)
  std::string loaded_name;          // the model the game thread asked for (game thread)
  std::atomic<int> state{0};        // 0 loading, 1 playing, -1 the policy did not load
  std::atomic<int> delay{0};
  // worker thread only
  const Policy* policy = nullptr;
  std::string loaded_path;
  int code = 0;
  Buffers buffers;
  Memory memory;
  std::mt19937 rng{0x9E3779B9u};
  double spent = 0;
  int steps = 0, late = 0;
};

void work(Worker* worker) {
  Worker& w = *worker;
#ifdef _WIN32
  // Above normal, as the renderer: the game's own thread runs at the highest priority, and a starved
  // step would make the answer late.
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
  for (;;) {
    Job job;
    std::string path, name;
    {
      std::unique_lock<std::mutex> lk(w.m);
      w.cv.wait(lk, [&] { return w.stop || !w.jobs.empty(); });
      if (w.stop) return;
      job = w.jobs.front();
      w.jobs.pop_front();
      if (job.generation != w.generation) continue;
      path = w.path;
      name = w.name;
    }
    if (job.load || !w.policy || w.loaded_path != path) {
      w.policy = load_policy(path);
      w.loaded_path = path;
      if (w.policy) {
        w.code = name_code(*w.policy, name);
        w.delay = w.policy->delay;
        host::log("phillip: P%d plays like name code %d (%s)", w.port + 1, w.code, name.empty() ? "its default" : name.c_str());
      }
      w.state = w.policy ? 1 : -1;
      if (w.policy) start(*w.policy, w.buffers);
      w.memory.reset();
      w.rng.seed(0x9E3779B9u ^ (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count() ^ ((uint32_t)w.port * 0x85EBCA6Bu));
      job.reset = true;
      if (job.load) continue;
    }
    if (!w.policy) continue;
    if (job.reset) start(*w.policy, w.buffers);
    Act a;
    const double t0 = host::now_seconds();
    observe(*w.policy, w.buffers, job.obs, w.code, job.reset, w.rng, w.memory);
    if (run(*w.policy, w.buffers)) a = decode(*w.policy, w.buffers);   // a failed step answers neutral
    w.spent += host::now_seconds() - t0;
    if (++w.steps == 3600) {
      host::log("phillip: P%d %.2f ms a step", w.port + 1, w.spent / w.steps * 1000.0);
      w.spent = 0;
      w.steps = 0;
    }
    {
      std::lock_guard<std::mutex> lk(w.m);
      if (job.generation == w.generation) w.answers[job.obs.frame] = a;
    }
    w.cv.notify_all();
  }
}

// ---- the match (game thread) ----------------------------------------------------------------------
// One of Phillip's ports: a player slot (0-3) it plays this match, the one fighter it plays against
// (the policies are one against one), and its own worker. Several ports can be Phillip's at once,
// each with its own policy and its own view of the match: two of them play each other.
struct Agent {
  Worker worker;
  bool live = false;            // Phillip plays this slot this match
  bool played = false;          // it did, kept after the game end (the replay's metadata is written then)
  std::string match_model;
  int opp = -1;                 // the player slot it plays against
  int pad = -1;                 // the controller port its fighter reads (its slot's own, or the setup's)
  int self_kind = -1;
  int index_delay = 18;
  bool next_reset = true;
  std::string choice;           // the AI asked for: a preset, a model, "" Auto
  int32_t last_frame = INT32_MIN;    // the last frame it was shown (bookend)
  int32_t first_frame = INT32_MIN;   // the first frame stepped this match
  uint32_t last_frame_retrace = 0;
  int32_t due_cached = INT32_MIN;
  Act act_cached;
};
constexpr int kSlots = 4;
Agent g_agents[kSlots];

struct Shutdown {
  ~Shutdown() {
    for (Agent& a : g_agents) {
      { std::lock_guard<std::mutex> lk(a.worker.m); a.worker.stop = true; }
      a.worker.cv.notify_all();
      if (a.worker.thread.joinable()) a.worker.thread.join();
    }
  }
} g_shutdown;

std::mutex g_config_mutex;
int g_ports = 0;                // a bit a port (bit 0 port 1), 0 off
std::string g_models[4];        // each port's AI: empty not Phillip's, a preset ("*" Auto), else a model
std::string g_names[4];         // the player each port's AI plays like; empty its model's own default
std::atomic<uint32_t> g_settings_serial{1};

// The model or preset slot `slot` asks for, empty for Auto (g_config_mutex held). A slot with no AI
// of its own (Training's CPU, when the AI is on another port) takes the first port's.
std::string model_for_locked(int slot) {
  std::string m = slot >= 0 && slot < 4 ? g_models[slot] : std::string();
  for (int i = 0; i < 4 && m.empty(); ++i) m = g_models[i];
  return m == "*" ? std::string() : m;
}
// The player it plays like, from the same port as its AI.
std::string name_for_locked(int slot) {
  if (slot >= 0 && slot < 4 && !g_models[slot].empty()) return g_names[slot];
  for (int i = 0; i < 4; ++i) if (!g_models[i].empty()) return g_names[i];
  return {};
}

// The frame being recorded, as Slippi's events give it: every fighter by player slot (and its
// follower), the items, the Fountain's platforms. Each of Phillip's ports takes its own view of it.
struct Frame {
  int32_t frame = 0;
  int stage = 0;
  Fighter fighters[kSlots][2];
  float fod_left = 0, fod_right = 0;
  int item_count = 0;
  Item items[kItems];
};
Frame g_frame;
bool g_have_frame = false;
bool g_online = false;          // the match is between PCs: a frame can still change until it is final
std::map<int32_t, Frame> g_recent;   // then: the recorded frames not final yet, and the last that is (a rollback records them again)
int32_t g_final = INT32_MIN;         // the last one shown to him
int32_t g_newest = INT32_MIN;        // the last frame recorded
int g_team[kSlots] = {-1, -1, -1, -1};
int g_opp_gone[kSlots] = {};         // frames its opponent has not been on the stage
uint32_t g_match_retrace = 0;   // when the match started (a mode that records no frames is reported)
std::set<std::string> g_bad;    // policies that did not load: the CPU plays instead of them

bool any_live() {
  for (const Agent& a : g_agents) if (a.live) return true;
  return false;
}

// CharacterKind as the character select screen writes it -> the internal id the policies know.
int internal_kind(int external) {
  static const int kMap[] = {2, 3, 1, 24, 4, 5, 6, 17, 0, 18, 16, 8, 9, 12, 10, 15, 13, 14, 19, 7, 22, 20, 21, 26, 23, 25};
  return external >= 0 && external < (int)(sizeof kMap / sizeof kMap[0]) ? kMap[external] : -1;
}

void stop_agent(Agent& a, int slot, const char* why) {
  if (a.live) host::log("phillip: P%d stops (%s)", slot + 1, why);
  a.live = false;
  std::lock_guard<std::mutex> lk(a.worker.m);
  ++a.worker.generation;
  a.worker.jobs.clear();
  a.worker.answers.clear();
}

void stop_match(const char* why) {
  for (int s = 0; s < kSlots; ++s) stop_agent(g_agents[s], s, why);
}

bool mates(int a, int b) { return g_team[a] >= 0 && g_team[a] == g_team[b]; }

// Picks the slot's policy and starts loading it; true when the port may become Phillip's.
bool begin(int slot, int opp, int self_kind, int opp_kind, const Room* room) {
  std::string model, name;
  if (room) {
    model = room->ai[slot] == "*" ? std::string() : room->ai[slot];
    name = room->like[slot];
  } else {
    std::lock_guard<std::mutex> lk(g_config_mutex);
    model = model_for_locked(slot);
    name = name_for_locked(slot);
  }
  const std::string chosen = phillip_models::choose(self_kind, opp_kind, model);
  const phillip_models::Preset* preset = phillip_models::preset(model);
  if (preset) {
    if (preset->kind == phillip_models::Preset::Pro) name = preset->like;   // he plays like the pro
    // A preset gets the AI it wants by itself, for the next match (the select's window has usually done it by now).
    if (const std::string want = phillip_models::wants(self_kind, opp_kind, model); !want.empty() && want != chosen) {
      host::log("phillip: %s is wanted against %s", want.c_str(), phillip_models::character_name(opp_kind).c_str());
      phillip_models::download(want, true);
    }
  }
  if (chosen.empty()) {
    host::log("phillip: no downloaded AI plays %s against %s; P%d stays a CPU", phillip_models::character_name(self_kind).c_str(),
              phillip_models::character_name(opp_kind).c_str(), slot + 1);
    return false;
  }
  if (g_bad.count(chosen)) {
    host::log("phillip: %s did not load before; P%d stays a CPU", chosen.c_str(), slot + 1);
    return false;
  }
  if (!preset && chosen != model) host::log("phillip: %s does not play %s; %s plays instead", model.c_str(), phillip_models::character_name(self_kind).c_str(), chosen.c_str());
  if (!runtime_ready()) {
    host::log("phillip: P%d stays a CPU (%s)", slot + 1, g_runtime_status.c_str());
    return false;
  }
  int delay = 18;
  for (const phillip_models::Model& m : phillip_models::models()) if (m.name == chosen && m.delay > 0) delay = m.delay;
  Agent& a = g_agents[slot];
  a.live = true;
  a.played = true;
  a.match_model = chosen;
  a.choice = model;
  a.opp = opp;
  g_opp_gone[slot] = 0;
  a.pad = slot;
  a.self_kind = self_kind;
  a.index_delay = delay;
  a.next_reset = true;
  a.last_frame = INT32_MIN;
  a.first_frame = INT32_MIN;
  a.last_frame_retrace = 0;
  a.due_cached = INT32_MIN;
  a.act_cached = Act{};
  {
    Worker& w = a.worker;
    std::lock_guard<std::mutex> lk(w.m);
    w.port = slot;
    w.path = phillip_models::path_of(chosen);
    w.loaded_name = chosen;
    w.name = name;
    w.state = 0;
    w.delay = 0;
    Job load;
    load.generation = w.generation;
    load.load = true;
    w.jobs.push_back(load);
    if (!w.thread.joinable()) w.thread = std::thread(work, &w);
  }
  a.worker.cv.notify_all();
  host::log("phillip: P%d plays as %s against P%d's %s with %s (%d frames of delay)", slot + 1,
            phillip_models::character_name(self_kind).c_str(), opp + 1, phillip_models::character_name(opp_kind).c_str(), chosen.c_str(), delay);
  return true;
}

// The scenes that start a match (gmvs.c: each calls the match start with its StartMeleeData). Before
// the match is built, each chosen port's CPU becomes a player (slot type 0) whose controller is
// Phillip's; after, the setup gets its CPUs back, so the character select screen still shows them.
constexpr uint32_t kSceneEntries[3] = {0x8016E934u /* VS */, 0x8016EBC0u /* Sudden Death */, 0x8016EC28u /* Training */};
ppc::Fn g_scene_entry[3] = {};

// training: the Training scene, where Phillip plays the CPU (player 1 of the setup) whatever the AI
// ports; the setup's slot field (port + 1, 0 for the player's own) says which controller it reads.
// Returns the slots that became Phillip's (a bit a slot).
int prepare_match(const Slot* setup, bool training, const Room* room = nullptr) {
  int ports = 0;
  if (room) {
    for (int i = 0; i < kSlots; ++i) if (!room->ai[i].empty()) ports |= 1 << i;
  } else {
    std::lock_guard<std::mutex> lk(g_config_mutex);
    ports = g_ports;
  }
  stop_match("a new match");
  for (Agent& a : g_agents) { a.played = false; a.match_model.clear(); }
  g_have_frame = false;
  g_frame = Frame{};
  g_online = room && room->online;
  g_recent.clear();
  g_final = g_newest = INT32_MIN;
  g_match_retrace = host::retrace_count();
  if (!(ports & 0xF)) return 0;
  if ((!room && slippi::online::session_mode() >= 0) || slippi::playback::enabled()) {
    host::log("phillip: not online or in a replay");
    return 0;
  }
  if (!setup) return 0;
  // The types as the character screen left them: a slot Phillip takes is rewritten below.
  int type[kSlots], kind[kSlots];
  for (int i = 0; i < kSlots; ++i) { type[i] = setup[i].type; kind[i] = internal_kind(setup[i].character); g_team[i] = setup[i].team; }
  int taken = 0;
  for (int slot = 0; slot < kSlots; ++slot) {
    if (training ? slot != 1 : !(ports & (1 << slot))) continue;
    if (type[slot] != (g_online ? 0 : 1)) {
      if (training) host::log("phillip: Training has no CPU");
      else host::log("phillip: P%d is not a CPU on the character screen; Phillip does not play it", slot + 1);
      continue;
    }
    // Whom it plays: the first other fighter, a player or a CPU (another of Phillip's ports too).
    int opp = -1;
    for (int i = 0; i < kSlots && opp < 0; ++i)
      if (i != slot && type[i] <= 1 && !mates(i, slot)) opp = i;
    if (opp < 0) { host::log("phillip: no opponent for P%d", slot + 1); continue; }
    if (kind[slot] < 0 || kind[opp] < 0) continue;
    if (!begin(slot, opp, kind[slot], kind[opp], room)) continue;
    const int controller = setup[slot].controller;
    g_agents[slot].pad = controller >= 1 && controller <= 4 ? controller - 1 : slot;
    taken |= 1 << slot;
  }
  // Two of them reading one controller port (a setup that names the same one twice): the later
  // one keeps its own.
  for (int s = 0; s < kSlots; ++s)
    for (int t = 0; t < s; ++t)
      if ((taken & (1 << s)) && (taken & (1 << t)) && g_agents[s].pad == g_agents[t].pad) g_agents[s].pad = s;
  return taken;
}

// The VS character select screen (gmvsmode.c onEnterCss copies VS mode's remembered selections into
// gmVsMelee_CssData, 0x804807B0): each of Phillip's ports opens as a CPU with the chosen AI's character
// (with a preset for any fighter, the character it had, or a downloaded AI's), unless a player holds that port.
constexpr uint32_t kVsCssEnter = 0x801B14A0u, kVsCssData = 0x804807B0u;
// Training's character screen (gmtrainingmode.c gm_801B1B74 and its css_data): the CPU's entry is
// player 1, or player 0 when the player is on another port (gm_801B07B4).
constexpr uint32_t kTrainingCssEnter = 0x801B1B74u, kTrainingCssData = 0x8048E230u;
// The character screen's cursor (mncharsel.c mnCharSel_CursorThink), its doors (mnCharSel_803F0DFC,
// 0x24 bytes each: p_kind at 0x0B, is_hold_cpu_slider at 0x12) and the screen's CSSData pointer.
constexpr uint32_t kCursorThink = 0x802602A0u, kCssDoors = 0x803F0DFCu, kCssDataPtr = 0x804D6CB0u;
ppc::Fn g_css_enter = nullptr, g_training_css_enter = nullptr, g_cursor_think = nullptr;

// The character one of Phillip's ports shows: the chosen AI's, or with a preset for any fighter the one it had
// (`now`, external), or a downloaded AI's.
int css_character(const std::string& model, int now) {
  int want = model.empty() ? -1 : phillip_models::character_of(model);
  if (want < 0 && now >= 0 && now < 26) want = internal_kind(now);
  if (want < 0) want = phillip_models::character_of("");
  return want;
}

int external_kind(int internal) {
  for (int e = 0; e < 26; ++e) if (internal_kind(e) == internal) return e;
  return -1;
}

void css_enter(ppc::Context& c, uint8_t* m) {
  g_css_enter(c, m);
  int ports;
  std::string models[4];
  {
    std::lock_guard<std::mutex> lk(g_config_mutex);
    ports = g_ports;
    for (int i = 0; i < 4; ++i) models[i] = model_for_locked(i);
  }
  if (!(ports & 0xF) || slippi::online::session_mode() >= 0 || slippi::playback::enabled()) return;
  if (!host::try_ptr(kVsCssData, 0x148) || host::rd8(kVsCssData + 2) != 0) return;   // VS Melee's own screen
  for (int port = 1; port <= kSlots; ++port) {
    if (!(ports & (1 << (port - 1)))) continue;
    const uint32_t player = kVsCssData + 0x10u + 0x60u + 0x24u * (uint32_t)(port - 1);
    const int type = host::rd8(player + 1);
    if (type == 0) continue;   // a player is on that port
    const int now = (int8_t)host::rd8(player);
    const int want = css_character(models[port - 1], now);
    const int ext = external_kind(want);
    if (ext < 0) continue;
    if (ext != now) { host::wr8(player, (uint8_t)ext); host::wr8(player + 3, 0); }   // the character, its first colour
    host::wr8(player + 1, 1);   // a CPU
    host::log("phillip: P%d is a CPU %s on the character screen", port, phillip_models::character_name(want).c_str());
  }
}

void training_css_enter(ppc::Context& c, uint8_t* m) {
  g_training_css_enter(c, m);
  int ports;
  std::string model;
  {
    std::lock_guard<std::mutex> lk(g_config_mutex);
    ports = g_ports;
    model = model_for_locked(1);
  }
  if (!(ports & 0xF) || slippi::online::session_mode() >= 0 || slippi::playback::enabled()) return;
  if (!host::try_ptr(kTrainingCssData, 0x148)) return;
  const int cpu = host::rd16(kTrainingCssData) - 1 == 0 ? 1 : 0;
  const uint32_t player = kTrainingCssData + 0x10u + 0x60u + 0x24u * (uint32_t)cpu;
  const int now = (int8_t)host::rd8(player);
  const int ext = external_kind(css_character(model, now));
  if (ext < 0) return;
  if (ext != now) { host::wr8(player, (uint8_t)ext); host::wr8(player + 3, 0); }
  host::log("phillip: Training's CPU is %s", phillip_models::character_name(internal_kind(ext)).c_str());
}

// The VS screen's CPU level slider means nothing for Phillip's ports: while a cursor thinks, their
// doors count as having their sliders held already, so no cursor can pick them up.
void cursor_think(ppc::Context& c, uint8_t* m) {
  int ports;
  {
    std::lock_guard<std::mutex> lk(g_config_mutex);
    ports = g_ports;
  }
  uint32_t flags[kSlots] = {};
  const uint32_t css = host::rd32(kCssDataPtr);
  if ((ports & 0xF) && css && host::try_ptr(css, 4) && host::rd8(css + 2) == 0 && slippi::online::session_mode() < 0) {
    for (int port = 1; port <= kSlots; ++port) {
      if (!(ports & (1 << (port - 1)))) continue;
      const uint32_t door = kCssDoors + 0x24u * (uint32_t)(port - 1);
      if (host::rd8(door + 0x0B) == 1 && host::rd8(door + 0x12) == 0) { flags[port - 1] = door + 0x12; host::wr8(door + 0x12, 1); }
    }
  }
  g_cursor_think(c, m);
  for (uint32_t flag : flags) if (flag) host::wr8(flag, 0);
}

template <int N> void scene_entry(ppc::Context& c, uint8_t* m) {
  const uint32_t data = c.r[3];
  if (preview::active()) { g_scene_entry[N](c, m); return; }   // the launcher's preview match: not Phillip's
  Slot setup[kSlots];
  const bool there = host::try_ptr(data, 0x138) != nullptr;
  auto player = [data](int slot, uint32_t field) { return data + 0x60u + 0x24u * (uint32_t)slot + field; };
  for (int i = 0; there && i < kSlots; ++i) setup[i] = {(int8_t)host::rd8(player(i, 0)), host::rd8(player(i, 1)), host::rd8(player(i, 4))};
  const int taken = prepare_match(there ? setup : nullptr, N == 2);
  for (int slot = 0; slot < kSlots; ++slot)
    if (taken & (1 << slot)) host::wr8(player(slot, 1), 0);   // a player
  g_scene_entry[N](c, m);
  for (int slot = 0; slot < kSlots; ++slot)
    if (taken & (1 << slot)) host::wr8(player(slot, 1), 1);   // the CPU again, for the menus
}

// ---- Slippi's recording -> the frame each policy sees ------------------------------------------------
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
float bef(const uint8_t* p) { const uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.f; }

// The frame as slot `slot`'s policy sees it: itself and the fighter it plays against.
void submit_frame(int slot, const Frame& now) {
  Agent& a = g_agents[slot];
  if (!a.live || a.opp < 0 || a.opp >= kSlots) return;
  // The one he plays against is out of the match (his last stock, with others left): the next fighter there.
  if (now.fighters[a.opp][0].valid) g_opp_gone[slot] = 0;
  else if (++g_opp_gone[slot] >= 60)
    for (int i = 0; i < kSlots; ++i)
      if (i != slot && now.fighters[i][0].valid && !mates(i, slot)) {
        host::log("phillip: P%d plays against P%d from here", slot + 1, i + 1);
        a.opp = i;
        a.next_reset = true;
        g_opp_gone[slot] = 0;
        break;
      }
  Obs obs;
  obs.frame = now.frame;
  obs.stage = now.stage;
  obs.self = now.fighters[slot][0];
  obs.self_nana = now.fighters[slot][1];
  obs.opp = now.fighters[a.opp][0];
  obs.opp_nana = now.fighters[a.opp][1];
  obs.fod_left = now.fod_left;
  obs.fod_right = now.fod_right;
  obs.item_count = now.item_count;
  for (int i = 0; i < now.item_count && i < kItems; ++i) obs.items[i] = now.items[i];
  const int32_t frame = obs.frame;
  if (!obs.self.valid || !obs.opp.valid) return;   // a fighter not on stage (between stocks has its own states)
  Worker& w = a.worker;
  // Zelda and Sheik change into each other: the other one's policy plays from here.
  if (obs.self.kind != a.self_kind) {
    const std::string chosen = phillip_models::choose(obs.self.kind, obs.opp.kind, a.choice);
    a.self_kind = obs.self.kind;
    if (chosen.empty()) { stop_agent(a, slot, "no downloaded AI plays the character it became"); return; }
    std::lock_guard<std::mutex> lk(w.m);
    w.path = phillip_models::path_of(chosen);
    w.loaded_name = chosen;
    a.next_reset = true;
    host::log("phillip: P%d now %s with %s", slot + 1, phillip_models::character_name(a.self_kind).c_str(), chosen.c_str());
  }
  if (a.last_frame != INT32_MIN && frame != a.last_frame + 1) a.next_reset = true;
  if (a.first_frame == INT32_MIN) a.first_frame = frame;
  a.last_frame = frame;
  a.last_frame_retrace = host::retrace_count();
  {
    std::lock_guard<std::mutex> lk(w.m);
    Job job;
    job.generation = w.generation;
    job.reset = a.next_reset;
    job.obs = obs;
    w.jobs.push_back(job);
  }
  w.cv.notify_all();
  a.next_reset = false;
}

// A frame's events: frame start (0x3A), the pre-frame inputs, the items, each fighter's post-frame
// update, then the bookend (0x3C) once the frame's recording is complete.
void begin_frame(int32_t frame) {
  const int stage = g_frame.stage;
  const float left = g_frame.fod_left, right = g_frame.fod_right;
  g_frame = Frame{};
  g_frame.stage = stage;
  g_frame.fod_left = left;
  g_frame.fod_right = right;
  g_frame.frame = frame;
  g_have_frame = true;
  if (g_online)   // recorded again after a rollback: the platforms as they were then
    if (auto was = g_recent.find(frame - 1); was != g_recent.end()) {
      g_frame.fod_left = was->second.fod_left;
      g_frame.fod_right = was->second.fod_right;
    }
}

// The frame's recording is complete. Between PCs `final` says up to which frame every player's inputs are in: only those
// are shown to him (his policy remembers what it has seen and can't take a frame back), each once and in order.
void end_frame(int32_t final) {
  g_newest = g_frame.frame;
  if (!g_online) {
    for (int slot = 0; slot < kSlots; ++slot) submit_frame(slot, g_frame);
    return;
  }
  g_recent[g_frame.frame] = g_frame;
  for (auto it = g_recent.begin(); it != g_recent.end() && it->first <= std::min(final, g_newest); ++it) {
    if (it->first <= g_final) continue;
    g_final = it->first;
    for (int slot = 0; slot < kSlots; ++slot) submit_frame(slot, it->second);
  }
  g_recent.erase(g_recent.begin(), g_recent.lower_bound(g_final));
}

}  // namespace

void install() {
  static bool done = false;
  if (done) return;
  done = true;
  const ppc::Fn hooks[3] = {scene_entry<0>, scene_entry<1>, scene_entry<2>};
  for (int i = 0; i < 3; ++i) {
    g_scene_entry[i] = ppc::set_hook(kSceneEntries[i], hooks[i]);
    if (!g_scene_entry[i]) {
      ppc::set_hook(kSceneEntries[i], nullptr);
      host::log("phillip: match-start hook not installed at %08X", kSceneEntries[i]);
    }
  }
  const struct { uint32_t at; ppc::Fn hook; ppc::Fn* previous; } screens[3] = {
      {kVsCssEnter, css_enter, &g_css_enter}, {kTrainingCssEnter, training_css_enter, &g_training_css_enter},
      {kCursorThink, cursor_think, &g_cursor_think}};
  for (const auto& h : screens) {
    *h.previous = ppc::set_hook(h.at, h.hook);
    if (!*h.previous) {
      ppc::set_hook(h.at, nullptr);
      host::log("phillip: character screen hook not installed at %08X", h.at);
    }
  }
}

int match_start(const Slot setup[4], bool training, const Room* room) { return prepare_match(setup, training, room); }

void configure(const std::string models[4], const std::string names[4]) {
  int ports = 0;
  bool same = true;
  std::lock_guard<std::mutex> lk(g_config_mutex);
  for (int p = 0; p < kSlots; ++p) {
    if (!models[p].empty()) ports |= 1 << p;
    same = same && models[p] == g_models[p] && names[p] == g_names[p];
  }
  if (!same) {
    if (!ports) host::log("phillip: off");
    else {
      std::string list;
      for (int p = 0; p < kSlots; ++p)
        if (ports & (1 << p)) list += (list.empty() ? "P" : ", P") + std::to_string(p + 1) + " " + (models[p] == "*" ? std::string("Auto") : models[p]) + (names[p].empty() ? "" : " like " + names[p]);
      host::log("phillip: %s", list.c_str());
    }
  }
  g_ports = ports;
  for (int p = 0; p < kSlots; ++p) { g_models[p] = models[p]; g_names[p] = names[p]; }
  if (!same) g_settings_serial.fetch_add(1);
}

void port_setting(int port, std::string* model, std::string* name) {
  std::lock_guard<std::mutex> lk(g_config_mutex);
  const bool in = port >= 0 && port < 4;
  if (model) *model = in ? g_models[port] : std::string();
  if (name) *name = in ? g_names[port] : std::string();
}

uint32_t settings_serial() { return g_settings_serial.load(); }


void on_event(const uint8_t* p, uint32_t len) {
  if (!any_live() || len < 5) return;
  const int32_t frame = (int32_t)be32(p + 1);
  switch (p[0]) {
    case 0x3A:   // frame start
      begin_frame(frame);
      break;
    case 0x36:   // game start: the stage
      if (len >= 0x15) g_frame.stage = (int)((uint32_t)p[0x13] << 8 | p[0x14]);
      break;
    case 0x38: {  // a fighter after the frame
      if (len < 0x35) break;
      if (!g_have_frame || frame != g_frame.frame) begin_frame(frame);
      const int index = p[5];
      if (index < 0 || index >= kSlots) break;
      Fighter* f = &g_frame.fighters[index][p[6] != 0 ? 1 : 0];
      f->valid = true;
      f->kind = p[7];
      f->action = (int)((uint32_t)p[8] << 8 | p[9]);
      f->x = bef(p + 0x0A);
      f->y = bef(p + 0x0E);
      f->facing = bef(p + 0x12);
      f->percent = bef(p + 0x16);
      f->shield = bef(p + 0x1A);
      f->airborne = p[0x2F] != 0;
      f->jumps = p[0x32];
      f->hurtbox = p[0x34];
      break;
    }
    case 0x3B: {  // an item
      if (len < 0x26) break;
      if (!g_have_frame || frame != g_frame.frame) begin_frame(frame);
      if (g_frame.item_count >= kItems) break;
      Item& it = g_frame.items[g_frame.item_count++];
      it.kind = (uint16_t)((uint32_t)p[5] << 8 | p[6]);
      it.state = p[7];
      it.x = bef(p + 0x14);
      it.y = bef(p + 0x18);
      it.spawn = be32(p + 0x22);
      break;
    }
    case 0x3F:   // Fountain of Dreams: a platform's height (0 right, 1 left)
      if (len >= 10) (p[5] ? g_frame.fod_left : g_frame.fod_right) = bef(p + 6);
      break;
    case 0x3C:   // the frame's recording is complete
      if (g_have_frame && frame == g_frame.frame) end_frame(len >= 9 ? (int32_t)be32(p + 5) : frame);
      break;
    case 0x39:   // game end
      stop_match("the game ended");
      break;
    default: break;
  }
}

bool pad(int port, host::PadState& out) {
  int slot = -1;
  for (int s = 0; s < kSlots && slot < 0; ++s)
    if (g_agents[s].live && g_agents[s].pad == port) slot = s;
  if (slot < 0) return false;
  Agent& ag = g_agents[slot];
  Worker& w = ag.worker;
  if (w.state.load() < 0) {
    g_bad.insert(w.loaded_name);
    stop_agent(ag, slot, "its policy did not load; it stands still until the match ends");
    return false;
  }
  if (ag.last_frame == INT32_MIN) {
    static uint32_t warned = 0;
    if (host::retrace_count() - g_match_retrace > 600 && warned != g_match_retrace) {
      warned = g_match_retrace;
      host::log("phillip: no frames recorded in this mode: Slippi does not record it, so Phillip cannot see the match");
    }
    return false;
  }
  // No frame for a moment (paused, or the match is over without an end event): the real controller.
  if (host::retrace_count() - ag.last_frame_retrace > 8) return false;
  const int policy_delay = w.delay.load();
  const int delay = policy_delay > 0 ? policy_delay : ag.index_delay;
  // The answer due now was asked for `delay` frames ago (slippi-ai: the controller for frame t + delay
  // from the state after frame t); before that Phillip holds still, as it does on a game's first frames.
  // Between PCs the pad read now plays a few frames later on every PC (the netplay's delay): that much less is left of
  // his own, so he reacts as fast as he does here. What he answers to is final by then (7 frames of rollback at most).
  const int32_t due = (g_online ? g_newest + slippi::online::match_delay() : ag.last_frame) + 1 - delay;
  if (due != ag.due_cached) {
    Act a = ag.act_cached;
    if (g_online && due > ag.last_frame && due <= ag.last_frame + 12) {}   // not final yet: as he was
    else if (g_online && due > ag.last_frame) a = Act{};
    else if (due < ag.first_frame || w.state.load() != 1) a = Act{};
    else {
      std::unique_lock<std::mutex> lk(w.m);
      const bool got = w.cv.wait_for(lk, std::chrono::milliseconds(g_online ? 0 : 25), [&] { return w.answers.count(due) != 0; });
      if (got) a = w.answers[due];
      else if (++w.late % 60 == 1) host::log("phillip: P%d's answer for frame %d is late (%d so far)", slot + 1, due, w.late);
      w.answers.erase(w.answers.begin(), w.answers.upper_bound(due));
    }
    ag.due_cached = due;
    ag.act_cached = a;
  }
  const Act& a = ag.act_cached;
  auto axis = [](float v) { return (int8_t)std::clamp((int)std::lround(v * 80.f), -127, 127); };
  // Melee reads an analog shoulder from 43 (nothing) to 140 (all the way); the digital click is past it.
  auto shoulder = [](float v, bool click) { return (uint8_t)(click ? 255 : v <= 0.f ? 0 : std::clamp((int)std::lround(43.f + v * 97.f), 0, 140)); };
  out = host::PadState{};
  out.button = (uint16_t)(a.buttons & 0x1F7F);
  out.stick_x = axis(a.lx);
  out.stick_y = axis(a.ly);
  out.sub_x = axis(a.cx);
  out.sub_y = axis(a.cy);
  out.trig_l = shoulder(a.l, (a.buttons & 0x0040) != 0);
  out.trig_r = shoulder(a.r, (a.buttons & 0x0020) != 0);
  out.err = 0;
  return true;
}

int live_port(std::string* model) {
  for (int s = 0; s < kSlots; ++s)
    if (g_agents[s].played) {
      if (model) *model = g_agents[s].match_model;
      return s;
    }
  return -1;
}

int live_ports() {
  int mask = 0;
  for (int s = 0; s < kSlots; ++s) if (g_agents[s].played) mask |= 1 << s;
  return mask;
}

bool runtime_available() { return runtime_ready(); }
std::string runtime_status() {
  runtime_ready();
  std::lock_guard<std::mutex> lk(g_runtime_mutex);
  return g_runtime_status;
}

}  // namespace phillip_ai
