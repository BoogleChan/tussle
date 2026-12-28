// Pipeline recipes as the GX state a draw had (recipes.bin): the format Direct3D 11 and 12 have always
// saved and read (gx_d3d11.cpp / gx_d3d12.cpp PipelineRecipe), now read and written by Vulkan too.
// Unlike Vulkan's own vk_recipes.bin (which names SPIR-V files, so only fits the build that made it),
// these hold the state the shaders are generated from, so any build can use them: the release ships
// the ones gathered from play in shadercache/shipped/recipes.bin (tools/ship_pipeline_recipes.py), and
// a first session builds those pipelines before its first frame instead of hitching mid-match.
//
// File: u64 magic 0x3150535247505847, u64 count (at most kMax), u64 hash_bytes of the records, then
// the records. Every renderer reads <root>/recipes.bin and <root>/<folder>/recipes.bin.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

#include "gx_regs.h"
#include "gx_texture.h"   // hash_bytes

namespace gx::state_recipes {

struct Recipe {   // binary-compatible with the Direct3D renderers' PipelineRecipe
  uint32_t topology = 0, components = 0;   // topology: D3D12_PRIMITIVE_TOPOLOGY_TYPE (2 lines, 3 triangles)
  BPMemory bp{};
  uint32_t xf[0x58]{};
};
static_assert(sizeof(Recipe) == 8 + sizeof(BPMemory) + 0x58 * 4, "the file layout is the struct's");

constexpr uint64_t kMagic = 0x3150535247505847ull;
constexpr size_t kMax = 16384;
constexpr uint32_t kLines = 2, kTriangles = 3;

// Appends a file's recipes; false (nothing added) when it is missing, damaged or of another format.
inline bool read(const std::filesystem::path& path, std::vector<Recipe>& out) {
  std::ifstream f(path, std::ios::binary);
  uint64_t head[3]{};
  if (!f.read(reinterpret_cast<char*>(head), sizeof head) || head[0] != kMagic || head[1] > kMax) return false;
  std::vector<Recipe> r((size_t)head[1]);
  if (!r.empty() && !f.read(reinterpret_cast<char*>(r.data()), (std::streamsize)(r.size() * sizeof(Recipe)))) return false;
  if (hash_bytes(r.data(), r.size() * sizeof(Recipe)) != head[2]) return false;
  out.insert(out.end(), r.begin(), r.end());
  return true;
}

// <root>/recipes.bin, then every <root>/<folder>/recipes.bin (other renderers' and builds' caches, and
// the release's shipped/), each recipe once.
inline std::vector<Recipe> read_all(const std::filesystem::path& root) {
  std::vector<Recipe> all;
  read(root / "recipes.bin", all);
  std::error_code ec;
  for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code e2;
    if (it->is_directory(e2)) read(it->path() / "recipes.bin", all);
  }
  std::vector<Recipe> out;
  std::unordered_set<std::string> seen;
  for (const Recipe& r : all)
    if (out.size() < kMax && seen.insert(std::string(reinterpret_cast<const char*>(&r), sizeof r)).second) out.push_back(r);
  return out;
}

// Written beside itself and put in place, so a crash mid-write leaves the old file.
inline bool write(const std::filesystem::path& path, const std::vector<Recipe>& recipes) {
  const size_t n = recipes.size() < kMax ? recipes.size() : kMax;
  const uint64_t head[3] = {kMagic, n, hash_bytes(recipes.data(), n * sizeof(Recipe))};
  std::filesystem::path tmp = path;
  tmp += ".new";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(head), sizeof head);
    f.write(reinterpret_cast<const char*>(recipes.data()), (std::streamsize)(n * sizeof(Recipe)));
    if (!f) return false;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);
  return !ec;
}

}  // namespace gx::state_recipes
