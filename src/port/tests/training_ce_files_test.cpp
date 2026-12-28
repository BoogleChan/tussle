// Training CE's builder (runtime/host/training_ce_files.cpp) against TM-CE's own files: builds the four
// archives from the generated tables and a folder of the disc's files, and compares each with TM-CE's;
// then ensure() into a scratch folder twice (built the first time, left alone the second).
//   python tools/training_ce/embed_assets.py src/sourceport/game/training_ce/assets src/sourceport/game/akaneia/assets src/sourceport/game/remix/assets <gen>/training_ce_assets.h
//   g++ -std=c++17 -O2 -Isrc/port/runtime/host -I<gen> src/port/tests/training_ce_files_test.cpp
//       src/port/runtime/host/training_ce_files.cpp -o tce_test
//   tce_test <TM-CE dats folder> <disc files folder>...
// It also checks that a wrong disc file is refused. The disc's files are the player's: not in the repository.
#include "training_ce_files.h"

#include <chrono>
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <iterator>

static std::string sha1_hex(const std::vector<uint8_t>& input) {
  const uint64_t bits = uint64_t(input.size()) * 8;
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  auto rol = [](uint32_t v, unsigned n) { return (v << n) | (v >> (32 - n)); };
  const size_t blocks = input.size() / 64 + (input.size() % 64 < 56 ? 1 : 2);
  for (size_t block = 0; block < blocks; ++block) {
    uint32_t w[80]{};
    for (size_t i = 0; i < 64; ++i) {
      const size_t at = block * 64 + i;
      uint8_t v = 0;
      if (at < input.size()) v = input[at];
      else if (at == input.size()) v = 128;
      else if (at >= blocks * 64 - 8) v = uint8_t(bits >> ((blocks * 64 - 1 - at) * 8));
      w[i / 4] |= uint32_t(v) << (24 - (i % 4) * 8);
    }
    for (unsigned i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (unsigned i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
      else { f = b ^ c ^ d; k = 0xCA62C1D6; }
      const uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }
  char out[41];
  for (int i = 0; i < 5; ++i) std::snprintf(out + i * 8, 9, "%08x", h[i]);
  return out;
}

static bool load(const std::string& path, std::vector<uint8_t>& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: %s <TM-CE dats> <disc folder>...\n", argv[0]); return 2; }
  std::vector<std::string> folders(argv + 2, argv + argc);
  auto read = [&](const std::string& name, uint32_t offset, uint32_t size, std::vector<uint8_t>& out) {
    for (const auto& d : folders) {
      std::ifstream f(d + "/" + name, std::ios::binary);
      if (!f) continue;
      out.resize(size);
      return bool(f.seekg(offset).read((char*)out.data(), size));
    }
    return false;
  };
  std::vector<host_training_ce::File> files;
  std::string why;
  const auto begin = std::chrono::steady_clock::now();
  if (!host_training_ce::build(read, sha1_hex, files, &why)) { std::printf("FAIL: %s\n", why.c_str()); return 1; }
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
  int bad = 0;
  for (const auto& f : files) {
    std::vector<uint8_t> want;
    const bool same = load(std::string(argv[1]) + "/" + f.name, want) && want == f.data;
    std::printf("%-14s %6zu bytes  %s\n", f.name.c_str(), f.data.size(), same ? "same as TM-CE's" : "DIFFERENT");
    bad += !same;
  }
  std::printf("built %zu files in %.2f ms\n", files.size(), ms);

  // A disc whose GmPause.dat is not NTSC 1.02's: refused, nothing built.
  auto wrong = [&](const std::string& name, uint32_t offset, uint32_t size, std::vector<uint8_t>& out) {
    if (!read(name, offset, size, out)) return false;
    if (name == "GmPause.dat") for (auto& b : out) b ^= 0x5A;
    return true;
  };
  std::vector<host_training_ce::File> none;
  const bool refused = !host_training_ce::build(wrong, sha1_hex, none, &why) && none.empty();
  std::printf("wrong disc file: %s (%s)\n", refused ? "refused" : "NOT REFUSED", why.c_str());

  const std::filesystem::path dir = std::filesystem::temp_directory_path() / "tce_ensure_test";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  bool built1 = false, built2 = true;
  const bool ok1 = host_training_ce::ensure(dir, read, sha1_hex, &built1, &why);
  const bool ok2 = host_training_ce::ensure(dir, read, sha1_hex, &built2, &why);
  bool written = ok1 && ok2;
  for (const auto& f : files) {
    std::vector<uint8_t> have;
    written = written && load((dir / f.name).string(), have) && have == f.data;
  }
  const bool once = written && built1 && !built2;
  std::printf("ensure: %s\n", once ? "built once, then left alone" : "WRONG");
  std::filesystem::remove_all(dir, ec);
  return bad || !refused || !once;
}
