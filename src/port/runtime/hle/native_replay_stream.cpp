// SPDX-License-Identifier: GPL-2.0-or-later
#include "native_replay_stream.h"
#include <algorithm>
#include <cstring>
#include <ctime>
#include <string>

namespace slippi {
namespace {
void put32(std::vector<uint8_t>& out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(value >> shift));
}
int32_t frame_number(const uint8_t* payload) {
  const uint32_t bits = uint32_t(payload[0]) << 24 | uint32_t(payload[1]) << 16 | uint32_t(payload[2]) << 8 | payload[3];
  int32_t result;
  std::memcpy(&result, &bits, sizeof result);
  return result;
}
}  // namespace

bool NativeReplayStream::fail(const char* reason) {
  error_ = reason;
  return false;
}

bool NativeReplayStream::begin_slippi(const std::vector<uint8_t>& start, const std::vector<uint8_t>& codes, int64_t start_time) {
  *this = NativeReplayStream{};
  if (start.size() < 0x140 || start.size() > UINT16_MAX) return fail("invalid Game Start payload length");
  if (codes.size() > UINT16_MAX) return fail("Gecko list exceeds the declared 16-bit size");
  start_time_ = start_time;
  // SendGameInfo's command table (Recording/SendGameInfo.asm), in the order it writes it.
  table_ = {{0x36, uint16_t(start.size())}, {0x37, 66}, {0x38, 92}, {0x39, 6}, {0x3A, 12},
            {0x3B, 44}, {0x3C, 8}, {0x3D, uint16_t(codes.size())}, {0x10, 516}, {0x3F, 9},
            {0x40, 5}, {0x41, 8}};
  for (const auto& entry : table_) sizes_[entry.first] = entry.second;
  active_ = true;
  if (!append(0x36, start.data(), uint32_t(start.size()))) return false;
  // The list always goes through the message splitter, 512 bytes per part.
  for (size_t offset = 0; offset < codes.size() || offset == 0; offset += 512) {
    uint8_t part[516]{};
    const size_t size = std::min<size_t>(512, codes.size() - offset);
    if (size) std::memcpy(part, codes.data() + offset, size);
    part[512] = uint8_t(size >> 8); part[513] = uint8_t(size);
    part[514] = 0x3D; part[515] = offset + size == codes.size();
    if (!append(0x10, part, sizeof part)) return false;
    if (codes.empty()) break;
  }
  return true;
}

bool NativeReplayStream::begin_events(const std::vector<uint8_t>& raw, int64_t start_time) {
  *this = NativeReplayStream{};
  if (raw.size() < 2 || raw[0] != 0x35 || raw[1] < 4 || (raw[1] - 1) % 3 != 0 || raw.size() < size_t(1) + raw[1])
    return fail("no payload sizes");
  start_time_ = start_time;
  for (size_t at = 2; at + 3 <= size_t(1) + raw[1]; at += 3) table_.push_back({raw[at], uint16_t(raw[at + 1] << 8 | raw[at + 2])});
  for (const auto& entry : table_) sizes_[entry.first] = entry.second;
  active_ = true;
  for (size_t at = size_t(1) + raw[1]; at < raw.size() && !ended_;) {
    const auto found = sizes_.find(raw[at]);
    if (found == sizes_.end()) return fail("event not in the declared command table");
    if (raw.size() - at - 1 < found->second) break;
    if (!append(raw[at], raw.data() + at + 1, found->second)) return false;
    at += size_t(1) + found->second;
  }
  if (events_.empty() || events_[0] != 0x36) return fail("no Game Start");
  if (const auto end = sizes_.find(0x39); !ended_ && end != sizes_.end() && end->second > 0) {
    std::vector<uint8_t> e(end->second, 0);
    for (size_t k = 1; k < e.size() && k < 6; ++k) e[k] = 0xFF;
    return append(0x39, e.data(), uint32_t(e.size()));
  }
  return true;
}

bool NativeReplayStream::append(uint8_t command, const uint8_t* payload, uint32_t size) {
  if (!active_) return fail("event outside an active match");
  if (ended_) return false;   // Dolphin closes the file at Game End: what still comes is left out, the file stays good
  if (!error_.empty()) return false;
  if ((size && !payload) || size > UINT16_MAX || command == 0x35) return fail("invalid event payload");
  if (command == 0x36 && !events_.empty()) return fail("duplicate Game Start");
  const auto found = sizes_.find(command);
  if (found == sizes_.end()) return fail("event not in the declared command table");
  if (found->second != size) return fail("event payload size differs from the declared command table");
  if (events_.size() + size + 1 > 256u * 1024u * 1024u) return fail("recording exceeds 256 MiB");
  events_.push_back(command);
  if (size) events_.insert(events_.end(), payload, payload + size);
  // Dolphin's writer: the last frame and the character usage come from post-frame events.
  if (command == 0x38 && size >= 7) {
    last_frame_ = frame_number(payload);
    ++char_usage_[payload[4]][payload[6]];
  }
  if (command == 0x39) ended_ = true;
  return true;
}

std::vector<uint8_t> NativeReplayStream::payload_sizes() const {
  std::vector<uint8_t> out;
  if (!active_) return out;
  out.push_back(0x35); out.push_back(uint8_t(1 + table_.size() * 3));
  for (const auto& entry : table_) {
    out.push_back(entry.first);
    out.push_back(uint8_t(entry.second >> 8)); out.push_back(uint8_t(entry.second));
  }
  return out;
}

std::vector<uint8_t> NativeReplayStream::encode() const {
  if (!active_ || !error_.empty()) return {};
  std::vector<uint8_t> out = {'{', 'U', 3, 'r', 'a', 'w', '[', '$', 'U', '#', 'l'};
  put32(out, uint32_t(2 + table_.size() * 3 + events_.size()));
  out.push_back(0x35); out.push_back(uint8_t(1 + table_.size() * 3));
  for (const auto& entry : table_) {
    out.push_back(entry.first);
    out.push_back(uint8_t(entry.second >> 8)); out.push_back(uint8_t(entry.second));
  }
  out.insert(out.end(), events_.begin(), events_.end());
  // CEXISlippi::generateMetadata, as the Recomp's writer (exi_slippi.cpp) reproduces it.
  auto text = [&out](const std::string& t) {
    out.push_back('U'); out.push_back(uint8_t(t.size())); out.insert(out.end(), t.begin(), t.end());
  };
  char stamp[32] = {};
  const std::time_t when = std::time_t(start_time_);
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &when);
#else
  gmtime_r(&when, &tm);
#endif
  std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", &tm);
  text("metadata"); out.push_back('{');
  text("startAt"); out.push_back('S'); text(stamp);
  text("lastFrame"); out.push_back('l'); put32(out, uint32_t(last_frame_));
  text("players"); out.push_back('{');
  for (const auto& player : char_usage_) {
    text(std::to_string(player.first)); out.push_back('{');
    text("names"); out.push_back('{'); out.push_back('}');
    text("characters"); out.push_back('{');
    for (const auto& usage : player.second) {
      text(std::to_string(usage.first)); out.push_back('l'); put32(out, usage.second);
    }
    out.push_back('}'); out.push_back('}');
  }
  out.push_back('}');
  text("playedOn"); out.push_back('S'); text("dolphin");
  if (phillip_port_ >= 0) {   // as exi_slippi.cpp's
    text("phillipPort"); out.push_back('l'); put32(out, uint32_t(phillip_port_));
    text("phillipPorts"); out.push_back('l'); put32(out, uint32_t(phillip_ports_));
    text("phillipModel"); out.push_back('S'); text(phillip_model_.substr(0, 127));
  }
  if (!clip_frames_.empty()) {
    text("clipFrames"); out.push_back('[');
    for (const int32_t f : clip_frames_) { out.push_back('l'); put32(out, uint32_t(f)); }
    out.push_back(']');
  }
  out.push_back('}'); out.push_back('}');
  return out;
}
}  // namespace slippi
