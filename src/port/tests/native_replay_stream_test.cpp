// The Source Port's replay writer (runtime/hle/native_replay_stream): the file layout Slippi's
// recording codes and Dolphin's writer make, and that slippilib reads back.
// g++ -std=c++17 -I../runtime/hle native_replay_stream_test.cpp ../runtime/hle/native_replay_stream.cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_replay_stream.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
static uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

int main(int argc, char** argv) {
  std::vector<uint8_t> start(0x2F8, 1);
  slippi::NativeReplayStream stream;
  CHECK(!stream.begin_slippi({}, {}, 0));
  CHECK(stream.begin_slippi(start, std::vector<uint8_t>(600, 0xCD), 1700000000));
  // A frame: pre-frame, post-frame (frame -123, port 1, character 2), bookend.
  std::vector<uint8_t> pre(66, 2), post(92, 0), book(8, 4), game_end(6, 5);
  post[0] = 0xFF; post[1] = 0xFF; post[2] = 0xFF; post[3] = 0x85; post[4] = 1; post[6] = 2;
  CHECK(stream.append(0x37, pre.data(), (uint32_t)pre.size()));
  CHECK(stream.append(0x38, post.data(), (uint32_t)post.size()));
  CHECK(stream.append(0x3C, book.data(), (uint32_t)book.size()));
  CHECK(stream.last_frame() == -123);
  // Sizes must match the declared table.
  CHECK(!stream.append(0x3A, book.data(), 8));
  CHECK(stream.encode().empty());   // a failed stream writes nothing
  CHECK(stream.begin_slippi(start, std::vector<uint8_t>(600, 0xCD), 1700000000));
  CHECK(stream.append(0x37, pre.data(), (uint32_t)pre.size()));
  CHECK(stream.append(0x38, post.data(), (uint32_t)post.size()));
  CHECK(stream.append(0x3C, book.data(), (uint32_t)book.size()));
  stream.add_clip_frame(-123);
  CHECK(stream.append(0x39, game_end.data(), (uint32_t)game_end.size()));
  CHECK(stream.ended());
  CHECK(!stream.append(0x3C, book.data(), (uint32_t)book.size()));   // nothing after Game End
  const auto file = stream.encode();
  CHECK(!file.empty());
  // The raw element: the command table first (12 commands), then Game Start.
  const uint32_t raw_size = be32(file.data() + 11);
  CHECK(file.size() > 15 + raw_size);
  CHECK(file[15] == 0x35 && file[16] == 1 + 12 * 3);
  std::map<uint8_t, unsigned> sizes;
  for (size_t i = 17; i < 16u + file[16]; i += 3) sizes[file[i]] = unsigned(file[i + 1]) << 8 | file[i + 2];
  CHECK(sizes[0x36] == start.size() && sizes[0x38] == 92 && sizes[0x3D] == 600 && sizes[0x10] == 516);
  CHECK(file[16 + file[16]] == 0x36);
  // The Gecko list in two split parts (600 bytes: 512 + 88).
  const size_t first_part = 16 + file[16] + 1 + start.size();
  CHECK(file[first_part] == 0x10 && file[first_part + 1 + 514] == 0x3D && file[first_part + 1 + 515] == 0);
  const size_t second_part = first_part + 517;
  CHECK(file[second_part] == 0x10 && file[second_part + 1 + 515] == 1);
  // The metadata: lastFrame, the character usage, playedOn, the clip mark.
  const std::string text(file.begin(), file.end());
  const auto has = [&](const std::string& s) { return text.find(s) != std::string::npos; };
  CHECK(has(std::string("U\x09lastFramel\xFF\xFF\xFF\x85", 16)));
  CHECK(has("U\x01" "1{U\x05names{}U\x0a" "characters{U\x01" "2l"));
  CHECK(has("U\x08playedOnSU\x07" "dolphin"));
  CHECK(has(std::string("U\x0a" "clipFrames[l\xFF\xFF\xFF\x85]", 19)));
  CHECK(has("startAtSU\x14" "2023-11-14T22:13:20Z"));
  if (argc > 1) {
    std::ofstream out(argv[1], std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), (std::streamsize)file.size());
    CHECK(out.good());
  }
  std::puts("native replay stream tests passed");
}
