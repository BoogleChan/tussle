// A Slippi replay (.slp) built from the events the Source Port's game hands the host, laid out as
// Slippi's recording codes and Dolphin's writer make it, so Slippi's tools and the replay check read it
// like any other. The Recomp records through its Slippi device instead (exi_slippi.cpp).
// From Melee Unlocked 1.0.95's runtime/hle/native_replay_stream (GPL-2.0-or-later), without its mod
// profile, MU option keys and the replay viewer's rewind.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace slippi {
class NativeReplayStream {
 public:
  // Starts a match: the command table SendGameInfo declares (every event it can send, in its order),
  // the Game Start event, and the Gecko list always through the message splitter. Payloads exclude
  // the command byte. start_time is the UTC second the game started (the metadata's startAt).
  bool begin_slippi(const std::vector<uint8_t>& game_start, const std::vector<uint8_t>& gecko_codes, int64_t start_time);
  // A match from its raw event block (payload_sizes() and then events(), as a live stream brings it), as far as it goes:
  // whole events only, and a game end (unresolved) when it has none.
  bool begin_events(const std::vector<uint8_t>& raw, int64_t start_time);
  bool append(uint8_t command, const uint8_t* payload, uint32_t size);
  // The frames marked with the clip buttons during the match (metadata "clipFrames", as the Recomp
  // writes it; other Slippi tools skip keys they do not know).
  void add_clip_frame(int32_t frame) { clip_frames_.push_back(frame); }
  const std::vector<int32_t>& clip_frames() const { return clip_frames_; }
  // Phillip's AI played: the first of its ports, every one (a bit a port) and that one's model (metadata
  // "phillipPort", "phillipPorts", "phillipModel", as the Recomp writes them; the replay list marks the game).
  void set_phillip(int port, int ports, const std::string& model) { phillip_port_ = port; phillip_ports_ = ports; phillip_model_ = model; }
  // The whole file: the raw event block, then Dolphin's metadata (start time, last frame, per port the
  // frames played by each character, playedOn).
  std::vector<uint8_t> encode() const;
  // The raw event block as it stands, for a live stream (watching a lobby room's match, lobby_watch.h): the
  // payload-sizes event, then events() from its start (encode()'s raw element without the file around it).
  std::vector<uint8_t> payload_sizes() const;
  const std::vector<uint8_t>& events() const { return events_; }
  const std::string& error() const { return error_; }
  bool active() const { return active_; }
  bool ended() const { return ended_; }       // the Game End event arrived: the file is complete
  int64_t start_time() const { return start_time_; }
  int32_t last_frame() const { return last_frame_; }

 private:
  bool fail(const char* reason);
  std::map<uint8_t, uint16_t> sizes_;
  std::vector<std::pair<uint8_t, uint16_t>> table_;            // Slippi's declared command table, in order
  std::map<uint8_t, std::map<uint8_t, uint32_t>> char_usage_;  // port -> character -> frames
  std::vector<int32_t> clip_frames_;
  int phillip_port_ = -1, phillip_ports_ = 0;
  std::string phillip_model_;
  int64_t start_time_ = 0;
  std::vector<uint8_t> events_;
  std::string error_;
  int32_t last_frame_ = -123;
  bool active_ = false, ended_ = false;
};
}  // namespace slippi
