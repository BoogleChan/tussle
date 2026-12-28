// Offline check of options_label.h on the user's own menu files (not part of ctest: it needs them).
//   g++ -std=c++17 -O1 -Iruntime/hle tests/options_label/options_label_check.cpp -o /tmp/options_label_check
//   /tmp/options_label_check <menu_files folder> <out folder>
// Reads MnMaAll.usd's plate labels the way options_entry.cpp reads them from RAM (MenMainCursor_Top's
// fourth material animation joint, its image table), composes "Port Settings", writes it as a PNG
// (and the IA4 round trip), and encodes the description against SdMenu.usd's Screen Display string,
// decoding it back to text.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <zlib.h>

#include "options_label.h"

namespace {
struct Dat {
  std::vector<uint8_t> file, d;
  std::map<std::string, uint32_t> roots;
  bool load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    file.assign(std::istreambuf_iterator<char>(f), {});
    if (file.size() < 0x20) return false;
    const uint32_t dsize = be(file.data() + 4), nrel = be(file.data() + 8), nroot = be(file.data() + 12), nref = be(file.data() + 16);
    d.assign(file.begin() + 0x20, file.begin() + 0x20 + dsize);
    const size_t o = 0x20 + dsize + nrel * 4, st = o + (nroot + nref) * 8;
    for (uint32_t i = 0; i < nroot + nref; ++i)
      roots[(const char*)&file[st + be(&file[o + i * 8 + 4])]] = be(&file[o + i * 8]);
    return true;
  }
  static uint32_t be(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
  uint32_t u32(uint32_t o) const { return be(&d[o]); }
  uint16_t u16(uint32_t o) const { return (uint16_t)(d[o] << 8 | d[o + 1]); }
};

void png(const std::string& path, const options_label::Picture& p, int zoom) {
  const int w = p.w * zoom, h = p.h * zoom;
  std::vector<uint8_t> raw;
  for (int y = 0; y < h; ++y) {
    raw.push_back(0);
    for (int x = 0; x < w; ++x) {
      const size_t k = (size_t)(y / zoom) * p.w + x / zoom;
      const float a = p.a[k] / 255.0f;   // over the Options blue, as the plate is
      const uint8_t bg[3] = {40, 40, 90};
      for (int c = 0; c < 3; ++c) raw.push_back((uint8_t)(p.i[k] * a + bg[c] * (1 - a) + 0.5f));
    }
  }
  uLongf n = compressBound(raw.size());
  std::vector<uint8_t> z(n);
  compress(z.data(), &n, raw.data(), raw.size());
  z.resize(n);
  std::ofstream f(path, std::ios::binary);
  auto chunk = [&](const char* t, const std::vector<uint8_t>& b) {
    const uint8_t len[4] = {(uint8_t)(b.size() >> 24), (uint8_t)(b.size() >> 16), (uint8_t)(b.size() >> 8), (uint8_t)b.size()};
    f.write((const char*)len, 4);
    std::vector<uint8_t> tb(t, t + 4);
    tb.insert(tb.end(), b.begin(), b.end());
    f.write((const char*)tb.data(), (std::streamsize)tb.size());
    const uLong crc = crc32(0, tb.data(), (uInt)tb.size());
    const uint8_t c[4] = {(uint8_t)(crc >> 24), (uint8_t)(crc >> 16), (uint8_t)(crc >> 8), (uint8_t)crc};
    f.write((const char*)c, 4);
  };
  f.write("\x89PNG\r\n\x1a\n", 8);
  chunk("IHDR", {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 2, 0, 0, 0});
  chunk("IDAT", z);
  chunk("IEND", {});
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: options_label_check <menu_files> <out>\n"); return 2; }
  const std::string dir = argv[1], out = argv[2];
  Dat menu;
  if (!menu.load(dir + "/MnMaAll.usd") || !menu.roots.count("MenMainCursor_Top_matanim_joint")) { std::puts("FAIL: MnMaAll.usd"); return 1; }
  // The fourth material animation joint, depth first (as options_entry.cpp's label_table).
  std::vector<uint32_t> order, stack{menu.roots["MenMainCursor_Top_matanim_joint"]};
  while (!stack.empty() && order.size() < 64) {
    const uint32_t j = stack.back(); stack.pop_back();
    if (!j) continue;
    order.push_back(j);
    stack.push_back(menu.u32(j + 4));
    stack.push_back(menu.u32(j));
  }
  const uint32_t texanim = menu.u32(menu.u32(order.at(3) + 8) + 8), table = menu.u32(texanim + 0xC), count = menu.u16(texanim + 0x14);
  std::printf("labels: %u images\n", count);
  auto read = [&](int i) {
    const uint32_t desc = menu.u32(table + 4 * i);
    if (menu.u32(desc + 8) != 2 || menu.u16(desc + 4) != 176 || menu.u16(desc + 6) != 30) return options_label::Picture{};
    return options_label::decode_ia4(&menu.d[menu.u32(desc)], 176, 30);
  };
  const uint32_t ours = menu.u32(table + 4 * 22);
  std::printf("image 22: %ux%u format %u (the empty one: 8x4 format 2)\n", menu.u16(ours + 4), menu.u16(ours + 6), menu.u32(ours + 8));
  options_label::Picture pic;
  std::string why;
  if (!options_label::compose("Port Settings", read, pic, &why)) { std::printf("FAIL: %s\n", why.c_str()); return 1; }
  const std::vector<uint8_t> ia4 = options_label::encode_ia4(pic);
  const options_label::Picture back = options_label::decode_ia4(ia4.data(), pic.w, pic.h);
  std::printf("label: %dx%d, %zu bytes IA4\n", pic.w, pic.h, ia4.size());
  png(out + "/port_settings_label_cpp.png", back, 4);
  png(out + "/screen_display_label_cpp.png", read(21), 4);
  options_label::Picture replay;
  if (!options_label::compose("Replay", read, replay, &why)) { std::printf("FAIL: Replay: %s\n", why.c_str()); return 1; }
  png(out + "/replay_label_cpp.png", options_label::decode_ia4(options_label::encode_ia4(replay).data(), replay.w, replay.h), 4);
  std::printf("label: Replay made\n");
  // Every other label the port asks for, from the 33 pictures the game library hands over, and the drawn letters.
  auto read33 = [&](int i) { return i < 33 ? read(i) : options_label::Picture{}; };
  for (const char* text : {"Training CE", "Port Settings", "Replay", "Lobby", "Create lobby", "Enter code", "Enter room", "Leave lobby",
                           "BFHJKQUWXYZ", "fjkqwxz", "0123456789", "!?,':/()+.-", "ADGIMNOVghu"}) {
    options_label::Picture made;
    if (!options_label::compose(text, read33, made, &why)) { std::printf("FAIL: \"%s\": %s\n", text, why.c_str()); return 1; }
    if (!std::strcmp(text, "Training CE")) png(out + "/training_ce_label_cpp.png", made, 4);
  }
  std::printf("labels: every row's and every drawn letter made\n");

  Dat sd;
  if (!sd.load(dir + "/SdMenu.usd")) { std::puts("FAIL: SdMenu.usd"); return 1; }
  const uint32_t sis = sd.roots["SIS_MenuData"];
  const uint8_t* model = &sd.d[sd.u32(sis + 4 * 0x9C)];
  std::vector<uint8_t> header, tail, text;
  if (!options_label::split_sis(model, 64, header, tail)) { std::puts("FAIL: split"); return 1; }
  if (!options_label::encode_sis("Change the port settings for video, CRT and more.", header, tail, text)) { std::puts("FAIL: encode"); return 1; }
  std::string decoded;
  for (size_t k = header.size(); k + tail.size() < text.size();) {
    if (text[k] == 0x1A) { decoded += ' '; ++k; continue; }
    const int c = text[k + 1];
    decoded += c < 10 ? (char)('0' + c) : c < 0x24 ? (char)('A' + c - 10) : c < 0x3E ? (char)('a' + c - 0x24) : c == 0xE6 ? ',' : c == 0xE7 ? '.' : '?';
    k += 2;
  }
  std::printf("description: %zu header bytes, %zu tail bytes, %zu total: \"%s\"\n", header.size(), tail.size(), text.size(), decoded.c_str());
  std::printf("header:");
  for (uint8_t b : header) std::printf(" %02x", b);
  std::printf("\ntail:");
  for (uint8_t b : tail) std::printf(" %02x", b);
  // 1P > Training CE: in the look of Training's ("Free training for honing skills.", 0x8A).
  std::vector<uint8_t> h1, t1, d1;
  if (!options_label::split_sis(&sd.d[sd.u32(sis + 4 * 0x8A)], 160, h1, t1) ||
      !options_label::encode_sis("Community Edition - the Lab and its events.", h1, t1, d1)) { std::puts("FAIL: Training CE's description"); return 1; }
  std::printf("\nTraining CE's description: %zu bytes\n", d1.size());
  // Data > Replay: in the look of the Data menu's Special description (0xA3, one line).
  std::vector<uint8_t> h2, t2, d2;
  if (!options_label::split_sis(&sd.d[sd.u32(sis + 4 * 0xA3)], 160, h2, t2) ||
      !options_label::encode_sis("Watch your replays, their statistics and clips.", h2, t2, d2)) { std::puts("FAIL: Data description"); return 1; }
  std::printf("\nData description: %zu header bytes, %zu tail bytes, %zu total\n", h2.size(), t2.size(), d2.size());
  std::printf("OK\n");
  return 0;
}
