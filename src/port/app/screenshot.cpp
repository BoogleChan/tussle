// Screenshots for test runs (screenshot.h).
#include "screenshot.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "gx_core.h"
#include "host.h"

namespace app {
namespace {

uint32_t crc_table[256];
void crc_init() {
  for (uint32_t n = 0; n < 256; ++n) {
    uint32_t c = n;
    for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crc_table[n] = c;
  }
}
uint32_t crc(uint32_t c, const uint8_t* p, size_t n) {
  for (size_t i = 0; i < n; ++i) c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return c;
}
void be32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back(uint8_t(x >> 24)); v.push_back(uint8_t(x >> 16)); v.push_back(uint8_t(x >> 8)); v.push_back(uint8_t(x));
}
void chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
  be32(out, (uint32_t)data.size());
  const size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  be32(out, crc(0xFFFFFFFFu, out.data() + start, out.size() - start) ^ 0xFFFFFFFFu);
}

struct ScreenshotPacer final : gx::PresentPacer {
  ScreenshotOptions o;
  mutable uint32_t picture = 0;   // wants_pixels is asked once per presented picture, by every renderer
  mutable bool take = false;
  std::vector<uint8_t> rgb;

  bool wants_pixels() const override {
    ++picture;
    take = (o.every && picture % o.every == 0) || std::find(o.at.begin(), o.at.end(), picture) != o.at.end();
    return take;
  }
  void frame_pixels(const uint8_t* rgba, int width, int height, size_t pitch) override {
    if (!take || !rgba || width <= 0 || height <= 0) return;
    take = false;
    rgb.resize(size_t(width) * height * 3);
    for (int y = 0; y < height; ++y) {
      const uint8_t* s = rgba + size_t(y) * pitch;
      uint8_t* d = rgb.data() + size_t(y) * width * 3;
      for (int x = 0; x < width; ++x) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; s += 4; d += 3; }
    }
    char name[32];
    std::snprintf(name, sizeof name, "frame_%06u.png", picture);
    const std::string path = (std::filesystem::path(o.folder) / name).string();
    if (!write_png_rgb(path, rgb.data(), width, height)) host::log("screenshot: cannot write %s", path.c_str());
  }
  void frame_submitted() override {}
  void frame_ready() override {}
  void presented() override {}
};

ScreenshotPacer* g_pacer = nullptr;

}  // namespace

bool write_png_rgb(const std::string& path, const uint8_t* rgb, int width, int height) {
  if (!crc_table[1]) crc_init();
  // The picture as zlib data in stored (uncompressed) deflate blocks: each row is a filter byte (0)
  // and its pixels.
  const size_t row = size_t(width) * 3 + 1;
  std::vector<uint8_t> raw(row * height);
  for (int y = 0; y < height; ++y) {
    raw[y * row] = 0;
    std::copy(rgb + size_t(y) * width * 3, rgb + size_t(y + 1) * width * 3, raw.begin() + y * row + 1);
  }
  std::vector<uint8_t> z{0x78, 0x01};
  uint32_t a = 1, b = 0;
  for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
  for (size_t pos = 0; pos < raw.size() || raw.empty();) {
    const size_t n = std::min<size_t>(65535, raw.size() - pos);
    const bool last = pos + n == raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8));
    z.push_back(uint8_t(~n)); z.push_back(uint8_t(~n >> 8));
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
    if (last) break;
  }
  be32(z, (b << 16) | a);
  std::vector<uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<uint8_t> ihdr;
  be32(ihdr, (uint32_t)width); be32(ihdr, (uint32_t)height);
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});   // 8 bits, RGB, deflate, no filter method, no interlace
  chunk(out, "IHDR", ihdr);
  chunk(out, "IDAT", z);
  chunk(out, "IEND", {});
  std::ofstream f(path, std::ios::binary);
  f.write((const char*)out.data(), (std::streamsize)out.size());
  return bool(f);
}

void screenshot_start(const ScreenshotOptions& options) {
  if (options.folder.empty() || g_pacer) return;
  if (gx::present_pacer()) {
    host::log("screenshot: off (CRT mode or the MiSTer already takes the frame tap)");
    return;
  }
  std::error_code ec;
  std::filesystem::create_directories(options.folder, ec);
  g_pacer = new ScreenshotPacer;
  g_pacer->o = options;
  if (!g_pacer->o.every && g_pacer->o.at.empty()) g_pacer->o.every = 60;
  gx::set_present_pacer(g_pacer);
  host::log("screenshot: saving to %s (every %u pictures, %zu more chosen)", options.folder.c_str(), g_pacer->o.every,
            g_pacer->o.at.size());
}

void screenshot_stop() {
  if (!g_pacer) return;
  if (gx::present_pacer() == g_pacer) gx::set_present_pacer(nullptr);
  delete g_pacer;
  g_pacer = nullptr;
}

}  // namespace app
