// Window-free receive rules shared by NetplayClient and its regression test.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "slippi_net.h"

namespace slippi::receive {

// Caller holds selection_mutex_, timing_mutex_ and pad_mutex_. Confirmed pads
// can arrive and be ACKed before our first frame, even before this selection.
// Only a transition out of a started game owns stale inputs to discard.
inline void Selections(const PlayerSelections& incoming, PlayerSelections& merged, bool& running,
    std::deque<std::unique_ptr<Pad>>& pads) {
  merged.Merge(incoming);
  if (running) pads.clear();
  running = false;
}

// Each opponent crosses the rematch boundary independently. Consuming one
// shared flag lets only the first selection discard its previous game's pads.
inline void Selections(const PlayerSelections& incoming, PlayerSelections& merged,
    std::array<bool, REMOTE_PLAYER_MAX>& running, size_t peer,
    std::deque<std::unique_ptr<Pad>>& pads) {
  Selections(incoming, merged, running[peer], pads);
}

enum class PadError { None, TooSmall, TooMany };
struct PadResult { int64_t inputs; PadError error; };

// Preserve the receive path's size checks and frame ordering. Header parsing, checksums,
// timing and ACK emission remain in NetplayClient::OnData. Each pad is PAD_WIRE_SIZE bytes (the
// inputs and the RNG bits, Slippi 3.7.0); add(frame, bytes) stores one, oldest first.
constexpr int PAD_PACKET_OFFSET = 14;
template <typename Add>
inline PadResult PadInputs(int32_t frame, size_t size, int32_t head, Add&& add) {
  const int64_t count = (int64_t)frame - head;
  if (PAD_PACKET_OFFSET + count * PAD_WIRE_SIZE > (int64_t)size) return {count, PadError::TooSmall};
  if (count > 128) return {count, PadError::TooMany};
  for (int64_t i = count - 1; i >= 0; --i) add((int32_t)(frame - i), i);
  return {count, PadError::None};
}
inline PadResult PadInputs(int32_t frame, const uint8_t* data, size_t size,
    std::deque<std::unique_ptr<Pad>>& pads) {
  const int32_t head = pads.empty() ? 0 : pads.front()->frame;
  return PadInputs(frame, size, head, [&](int32_t f, int64_t i) {
    pads.push_front(std::make_unique<Pad>(f, &data[PAD_PACKET_OFFSET + i * PAD_WIRE_SIZE]));
  });
}

} // namespace slippi::receive
