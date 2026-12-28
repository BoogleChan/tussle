// SPDX-License-Identifier: GPL-2.0-or-later
// The character select's fighters in memory (runtime/hle/select_files.h). argv[1]: the disc image, argv[2]: a folder to
// write in; without them only the parts that need no disc run (the build's own run has none).
#define SELECT_FILES_TEST
#include "../runtime/cosmetics/skin.h"
#include "../runtime/hle/select_files.cpp"
#include <cstdio>

static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
namespace F = select_files;
static double ms_since(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}
static bool same(const F::Pieces& a, const F::Pieces& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) if (a[i].at != b[i].at || a[i].bytes != b[i].bytes) return false;
  return true;
}

int main(int argc, char** argv) {
  const std::filesystem::path folder = argc > 2 ? std::filesystem::path(argv[2]) : std::filesystem::temp_directory_path();
  const std::filesystem::path file = folder / "select_files_test.bin";
  const F::Image image{1459978240, 77};
  {
    F::Pieces p(2), q;
    p[0].at = 64; p[0].bytes.assign(96, 7);
    p[1].at = 4096; p[1].bytes.assign(32, 9);
    EXPECT(F::save(file, image, p));
    EXPECT(F::load(file, image, q) && same(p, q));
    EXPECT(!F::load(file, {image.size, 78}, q) && q.empty());   // another image
    EXPECT(!F::load(file, {image.size + 1, 77}, q));
    std::FILE* f = std::fopen(file.string().c_str(), "r+b");     // a damaged byte
    std::fseek(f, -5, SEEK_END); std::fputc(1, f); std::fclose(f);
    EXPECT(!F::load(file, image, q));
    EXPECT(F::save(file, image, p));                             // over the old one
    std::filesystem::resize_file(file, std::filesystem::file_size(file) - 8);   // cut short
    EXPECT(!F::load(file, image, q));
    std::filesystem::remove(file);
    EXPECT(!F::load(file, image, q));
    uint32_t at = 0, size = 0;
    EXPECT(!F::idle_of({}, at, size) && !F::idle_of(std::vector<uint8_t>(4096, 0xFF), at, size));
    EXPECT(F::gather({[](const std::string&, uint32_t*, uint32_t*) { return false; }, [](uint32_t, void*, uint32_t) { return false; }}).empty());
  }
  std::FILE* iso = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
  if (iso) {
    int reads = 0;
    auto read = [&](uint32_t at, void* to, uint32_t size) { ++reads; return _fseeki64(iso, at, SEEK_SET) == 0 && std::fread(to, 1, size, iso) == size; };
    std::vector<uint8_t> head(0x440), fst;
    read(0, head.data(), 0x440);
    fst.resize(F::be(head, 0x428));
    read(F::be(head, 0x424), fst.data(), (uint32_t)fst.size());
    auto find = [&](const std::string& name, uint32_t* at, uint32_t* size) {   // "PlFx.dat" anywhere, "audio/us/fox.ssm" by its path
      const uint32_t n = F::be(fst, 8);
      std::vector<std::pair<std::string, uint32_t>> in{{"", n}};
      for (uint32_t i = 1; i < n; ++i) {
        while (in.size() > 1 && i >= in.back().second) in.pop_back();
        const std::string own = (const char*)&fst[n * 12 + (F::be(fst, i * 12) & 0xFFFFFF)];
        if (fst[i * 12]) { in.push_back({in.back().first + own + "/", F::be(fst, i * 12 + 8)}); continue; }
        if (name == own || name == in.back().first + own) { *at = F::be(fst, i * 12 + 4); *size = F::be(fst, i * 12 + 8); return true; }
      }
      return false;
    };
    reads = 0;
    auto t = std::chrono::steady_clock::now();
    const F::Pieces p = F::gather({find, read});
    size_t bytes = 0;
    for (const auto& e : p) bytes += e.bytes.size();
    std::printf("gathered %zu pieces, %.1f MB, %d reads, %.0f ms\n", p.size(), bytes / 1048576.0, reads, ms_since(t));
    EXPECT(p.size() > 100 && bytes < (48u << 20));
    int idles = 0;
    for (int i = 0; i < F::kFighters; ++i) {
      const std::string costume = cosmetics::costume_file(i, 0), pl = costume.substr(0, 4);
      uint32_t at = 0, size = 0, a = 0, s = 0;
      if (!find(pl + ".dat", &at, &size)) { std::printf("no %s\n", pl.c_str()); continue; }
      std::vector<uint8_t> own(size);
      read(at, own.data(), size);
      const bool have = F::idle_of(own, a, s);
      if (have) ++idles; else std::printf("no idle of its own: %s\n", pl.c_str());
      for (const std::string& n : {costume, pl + ".dat"}) {
        EXPECT(find(n, &at, &size));
        bool in = false;
        for (const auto& e : p) in = in || (e.at <= at && at + size <= e.at + e.bytes.size());
        EXPECT(in);
      }
    }
    std::printf("%d idles\n", idles);
    EXPECT(idles >= 26);
    t = std::chrono::steady_clock::now();
    EXPECT(F::save(file, image, p));
    std::printf("saved, %.0f ms\n", ms_since(t));
    F::Pieces q;
    t = std::chrono::steady_clock::now();
    EXPECT(F::load(file, image, q) && same(p, q));
    std::printf("loaded, %.0f ms (in Windows' memory)\n", ms_since(t));
    std::filesystem::remove(file);
    std::fclose(iso);
  }
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed != 0;
}
