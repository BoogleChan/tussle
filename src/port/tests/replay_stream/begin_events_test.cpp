// NativeReplayStream::begin_events: a match kept from its raw events (a watched match with a clip marked,
// app/source/source_host.cpp live_keep). From src/port, with any .slp Slippi or the port wrote:
// g++ -std=c++17 -Iruntime/hle tests/replay_stream/begin_events_test.cpp runtime/hle/native_replay_stream.cpp && ./a.out game.slp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <fstream>
#include <iterator>
#include "native_replay_stream.h"
static int bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++bad; } } while (0)

int main(int argc, char** argv) {
  using slippi::NativeReplayStream;
  if (argc < 2) return 2;
  std::ifstream f(argv[1], std::ios::binary);
  const std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), {});
  CHECK(file.size() > 1000);
  if (bad) return 1;
  const uint32_t n = (uint32_t)file[11] << 24 | (uint32_t)file[12] << 16 | (uint32_t)file[13] << 8 | file[14];
  const std::vector<uint8_t> raw(file.begin() + 15, file.begin() + 15 + n);
  const auto block = [](const std::vector<uint8_t>& e) { return std::vector<uint8_t>(e.begin() + 15, e.begin() + 15 + ((uint32_t)e[11] << 24 | (uint32_t)e[12] << 16 | (uint32_t)e[13] << 8 | e[14])); };
  NativeReplayStream whole;
  CHECK(whole.begin_events(raw, 1700000000) && whole.ended());
  whole.add_clip_frame(600);
  CHECK(block(whole.encode()) == raw);   // the same events, byte for byte
  // Cut anywhere (they stopped watching): whole events only, then a game end.
  for (size_t cut = raw.size() / 3; cut < raw.size() / 3 + 300; ++cut) {
    NativeReplayStream part;
    CHECK(part.begin_events(std::vector<uint8_t>(raw.begin(), raw.begin() + (std::ptrdiff_t)cut), 0) && part.ended());
    const std::vector<uint8_t> b = block(part.encode());
    CHECK(b.size() <= cut + 7 && std::equal(b.begin(), b.end() - 7, raw.begin()) && b[b.size() - 7] == 0x39);
  }
  NativeReplayStream none;
  CHECK(!none.begin_events({}, 0) && !none.begin_events({0x35, 4, 0x36}, 0) && none.encode().empty());
  std::printf(bad ? "%d failed\n" : "begin_events: all good (last frame %d)\n", bad ? bad : whole.last_frame());
  return bad != 0;
}
