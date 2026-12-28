// Input suggestions for Slippi Online (Slippi 3.7.0). Port of the input-suggestions crate of
// slippi-rust-extensions.
//
// The game reads the controller once per frame, but the GameCube adapter delivers new reports
// several times per frame. Whenever a report changes the local input by enough to matter, it is
// sent to the opponents right away as a suggestion tagged with the frame it will first apply to.
// A client that has to predict an opponent's input uses the newest applicable suggestion instead of
// repeating the last input it received. Suggestions only ever feed predictions: the game records
// every prediction and rolls back when the real input differs, so every client still runs on the
// real inputs.
//
// All state is behind one mutex: the adapter read thread, the simulation thread and the netplay
// thread all reach it.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace slippi::suggestions {

constexpr int PAD_SIZE = 8;                  // buttons, sticks and triggers
constexpr int REPORT_SIZE = 12;              // the game's full pad report
constexpr int PREDICTED_FRAME_COUNT = 7;     // ROLLBACK_MAX_FRAMES
constexpr int ADAPTER_REPORT_SIZE = 37;
// START_SYNC_FRAME in Online.s: the game zeroes every input polled before START_SYNC_FRAME - delay.
constexpr int32_t START_SYNC_FRAME = 78;

using Pad = std::array<uint8_t, PAD_SIZE>;

// Turns an adapter report into the pad the game would send for the given adapter port, the way the
// game's own read would: origin, bindings and the controller options, then the game's rest clamp.
// Returns nothing while that port has no controller or no origin yet.
using Transform = std::optional<Pad> (*)(int adapter_port, const uint8_t report[ADAPTER_REPORT_SIZE]);
void set_transform(Transform transform);

struct GameConfig {
  bool enabled = false;                // the setting is on and no bot is in the game
  uint8_t local_player_idx = 0;
  uint8_t remote_player_count = 0;
  uint8_t delay = 0;
  int source_port = -1;                // the adapter port the local player's game port reads, -1 when none
  // The game port a sampler reads (slippi_net.cpp, about once a millisecond) when the local player's
  // controller is not on the GameCube adapter (XInput, Switch Pro, HID, keyboard); -1 when unused.
  int sample_port = -1;
};

struct LocalFrame {
  int32_t frame = 0;
  bool is_skip = false;                // skipped for time sync: not sent, and polled again
  bool is_advancing = false;
  bool has_poll = false;
  uint64_t poll_count = 0;             // game polls of the source adapter port (or of the game, sampled), this frame's included
  Pad sent_pad{};                      // what the game sent (or would have, on a skipped frame)
};

struct Suggestion {
  int32_t target_frame = 0;            // in the sender's frame numbering, delay included
  uint32_t seq = 0;
  Pad pad{};
};

void start_game(const GameConfig& config);
void end_game();
std::optional<Suggestion> on_local_frame(const LocalFrame& info);
// Adapter read thread: poll_counts are the game's poll counts of the four adapter ports at the moment
// the report was stored.
std::optional<Suggestion> on_adapter_report(const uint64_t poll_counts[4], const uint8_t report[ADAPTER_REPORT_SIZE]);
// Sampler thread: the pad the game would send now (the 8 bytes, rest clamp applied) and the game's
// poll count (host::input_game_polls) when it was read.
std::optional<Suggestion> on_sampled_pad(uint64_t poll_count, const Pad& pad);
// The game port to sample, -1 when no game is running or it reads the adapter.
int sample_port();
void on_remote_suggestion(int remote_idx, int32_t target_frame, uint32_t seq, const uint8_t pad[PAD_SIZE]);
void on_remote_input(int remote_idx, int32_t frame, const uint8_t pad[PAD_SIZE]);
void reset_remote(int remote_idx);
// A suggestion the client held back, since every other player takes early inputs. For the log's count.
void note_not_needed();
// The inputs the game should use for each of the frames after latest_frame if it has to predict
// them. Every slot is `latest` unless a suggestion applies.
void fill_predictions(int remote_idx, int32_t latest_frame, bool is_disconnected, const uint8_t latest[REPORT_SIZE],
                      uint8_t out[PREDICTED_FRAME_COUNT * REPORT_SIZE]);
// For the end-of-game log line.
struct Stats { uint32_t sent = 0, received = 0; bool sending = false, any_ignored = false; };
Stats stats();

// Pure rules, shared with the tests.
bool is_meaningful_change(const Pad& prev, const Pad& next);
uint16_t wrong_buttons(const Pad& predicted, const Pad& real);
uint32_t analog_error(const Pad& predicted, const Pad& real);
void rest_clamp(int8_t& x, int8_t& y);   // section 2 of TriggerSendInput.asm

}  // namespace slippi::suggestions
