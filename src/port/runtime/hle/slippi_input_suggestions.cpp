// Input suggestions (see slippi_input_suggestions.h). Port of slippi-rust-extensions'
// input-suggestions crate (lib.rs, pad.rs, remote.rs) as of Slippi 3.7.0.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_input_suggestions.h"
#include "host.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

namespace slippi::suggestions {
namespace {

// Triggers at or below this value are treated as released by the ASM's rollback comparison.
constexpr uint8_t TRIGGER_DEADZONE = 42;
// Sticks with both axes within this many units of center are snapped to center by the ASM.
constexpr int STICK_REST_UNITS = 2;

// ---------------------------------------------------------------- remote player (remote.rs)
// Suggestions for frames further than this past the latest real input are garbage, for instance
// packets from a previous game.
constexpr int32_t MAX_SUGGESTION_LEAD_FRAMES = 120;
constexpr size_t MAX_STORED_SUGGESTIONS = 512;
// A player whose suggestions keep disagreeing with their real inputs only makes the game look
// worse. Each suggestion is checked once, against the real input for the frame it targets, and a
// mistake the previous input didn't make adds its cost to a bucket that drains one point every
// FRAMES_PER_DRAINED_POINT frames. Past IGNORE_AFTER_POINTS the player's suggestions are ignored for
// the rest of the game.
constexpr uint32_t IGNORE_AFTER_POINTS = 15;
constexpr uint32_t FRAMES_PER_DRAINED_POINT = 200;
constexpr uint32_t WRONG_BUTTON_COST = 3;
constexpr uint32_t FARTHER_ANALOG_COST = 1;

struct RemoteSuggestion { int32_t target_frame; uint32_t seq; Pad pad; };

uint32_t worse_cost(const Pad& previous, const Pad& suggested, const Pad& real) {
  const uint16_t previous_wrong = wrong_buttons(previous, real);
  const uint16_t suggested_wrong = wrong_buttons(suggested, real);
  if (suggested_wrong & ~previous_wrong) return WRONG_BUTTON_COST;
  if (suggested_wrong == previous_wrong && analog_error(suggested, real) > analog_error(previous, real)) return FARTHER_ANALOG_COST;
  return 0;
}

struct Remote {
  uint8_t port = 0;
  std::deque<RemoteSuggestion> suggestions;
  bool has_latest = false;
  int32_t latest_frame = 0;
  Pad latest_pad{};
  uint32_t worse_bucket = 0;
  bool ignored = false;

  explicit Remote(uint8_t p) : port(p) {}

  void on_suggestion(int32_t target_frame, uint32_t seq, const Pad& pad) {
    const int32_t latest = has_latest ? latest_frame : 0;
    if (ignored || target_frame <= latest || target_frame > latest + MAX_SUGGESTION_LEAD_FRAMES) return;
    if (suggestions.size() >= MAX_STORED_SUGGESTIONS) suggestions.pop_front();
    suggestions.push_back({target_frame, seq, pad});
  }

  // The newest suggestion that applies to `frame` when the latest real input is for latest_frame:
  // a suggestion for frame T describes the input from T onward, so it applies when T <= frame, and
  // it is only newer than the real inputs when T > latest_frame.
  const RemoteSuggestion* best(int32_t latest, int32_t frame) const {
    const RemoteSuggestion* found = nullptr;
    for (const auto& s : suggestions)
      if (s.target_frame > latest && s.target_frame <= frame && (!found || s.seq > found->seq)) found = &s;
    return found;
  }

  void fill(int32_t latest, const uint8_t report[REPORT_SIZE], uint8_t out[PREDICTED_FRAME_COUNT * REPORT_SIZE]) const {
    for (int k = 0; k < PREDICTED_FRAME_COUNT; ++k) {
      uint8_t* slot = out + k * REPORT_SIZE;
      std::memcpy(slot, report, REPORT_SIZE);
      if (const RemoteSuggestion* s = best(latest, latest + 1 + k)) {
        // Suggestions only have the inputs; the rest of the report is zero
        std::memset(slot, 0, REPORT_SIZE);
        std::memcpy(slot, s->pad.data(), PAD_SIZE);
      }
    }
  }

  // True when this input is the one that got the player's suggestions ignored.
  bool on_real_input(int32_t frame, const Pad& pad) {
    const bool had_previous = has_latest;
    const int32_t previous_frame = latest_frame;
    const Pad previous_pad = latest_pad;
    if (had_previous && frame <= previous_frame) return false;
    has_latest = true; latest_frame = frame; latest_pad = pad;

    // Check the suggestion in effect for this frame against what the player actually did
    worse_bucket = worse_bucket > 0 ? worse_bucket - 1 : 0;
    if (const RemoteSuggestion* s = best(frame - 1, frame); s && had_previous && previous_frame == frame - 1)
      worse_bucket += worse_cost(previous_pad, s->pad, pad) * FRAMES_PER_DRAINED_POINT;

    // Nothing at or before the latest real input is needed for predictions any more
    suggestions.erase(std::remove_if(suggestions.begin(), suggestions.end(), [&](const RemoteSuggestion& s) { return s.target_frame <= frame; }),
                      suggestions.end());

    if (ignored || worse_bucket <= IGNORE_AFTER_POINTS * FRAMES_PER_DRAINED_POINT) return false;
    ignored = true;
    suggestions.clear();
    return true;
  }
};

// ---------------------------------------------------------------- local game (lib.rs)
struct PendingReport { uint64_t poll_count; uint8_t report[ADAPTER_REPORT_SIZE]; bool is_pad; Pad pad; };

struct Game {
  GameConfig config;
  bool sending = false;
  bool has_handled = false;
  uint64_t handled_poll_count = 0;   // the game's poll count as of the frame most recently handled
  int32_t next_poll_frame = 1;       // the frame the next game poll is sent as (before delay)
  bool has_communicated = false;
  Pad last_communicated{};           // the newest input the opponents know about from us
  bool has_pending = false;
  PendingReport pending{};
  uint32_t next_seq = 0;
  std::vector<Remote> remotes;
  uint32_t sent = 0, received = 0;
  uint32_t not_needed = 0;           // of `sent`, the ones the client held back (note_not_needed)

  explicit Game(const GameConfig& c) : config(c) {
    sending = c.enabled && ((c.source_port >= 0 && c.source_port < 4) || (c.sample_port >= 0 && c.sample_port < 4));
    for (uint8_t i = 0; i < c.remote_player_count; ++i) remotes.emplace_back((uint8_t)(i >= c.local_player_idx ? i + 1 : i));
  }
  int32_t delay() const { return config.delay; }
  bool can_send() const { return sending && has_handled; }

  std::optional<Suggestion> suggest(const Pad& pad) {
    // The ASM zeroes inputs polled before this frame, so there is nothing to suggest
    if (next_poll_frame < START_SYNC_FRAME - delay()) return std::nullopt;
    if (!has_communicated || !is_meaningful_change(last_communicated, pad)) return std::nullopt;
    ++next_seq;
    last_communicated = pad;
    ++sent;
    return Suggestion{next_poll_frame + delay(), next_seq, pad};
  }
};

Transform g_transform = nullptr;
std::mutex g_mutex;
std::optional<Game> g_game;

std::optional<Pad> transform(int port, const uint8_t report[ADAPTER_REPORT_SIZE]) {
  Transform t = g_transform;
  return t ? t(port, report) : std::nullopt;
}

// The control stick and c-stick (x, y, x, y) as Melee sees them, in units of 1/80, each stick pulled
// back inside the unit circle. Melee's own rounding is left out; it only matters at a range's edge.
std::array<float, 4> melee_sticks(const Pad& pad) {
  auto clamp = [](uint8_t xb, uint8_t yb, float& x, float& y) {
    x = (float)(int8_t)xb; y = (float)(int8_t)yb;
    const float h = std::hypot(x, y);
    const float scale = h > 0 ? std::min(80.0f / h, 1.0f) : 1.0f;
    x *= scale; y *= scale;
  };
  std::array<float, 4> s{};
  clamp(pad[2], pad[3], s[0], s[1]);
  clamp(pad[4], pad[5], s[2], s[3]);
  return s;
}

}  // namespace

// ---------------------------------------------------------------- pure rules (pad.rs)
void rest_clamp(int8_t& x, int8_t& y) {
  auto at_rest = [](int8_t v) { return v >= -STICK_REST_UNITS && v <= STICK_REST_UNITS; };
  if (at_rest(x) && at_rest(y)) { x = 0; y = 0; }
}

uint16_t wrong_buttons(const Pad& p, const Pad& r) {
  return (uint16_t)((((p[0] ^ r[0]) & 0x1F) << 8) | ((p[1] ^ r[1]) & 0x7F));
}

uint32_t analog_error(const Pad& p, const Pad& r) {
  auto axis = [&](int i) { return (uint32_t)std::abs((int)(int8_t)p[i] - (int)(int8_t)r[i]); };
  auto trigger = [&](int i) -> uint32_t {
    const uint8_t a = p[i], b = r[i];
    if (a <= TRIGGER_DEADZONE && b <= TRIGGER_DEADZONE) return 0;
    return (uint32_t)std::abs((int)a - (int)b);
  };
  return std::max(axis(2), axis(3)) + std::max(axis(4), axis(5)) + std::max(trigger(6), trigger(7));
}

// Only changes that can start a new action in Melee, from SSBM Arte's list (leaving out tap jump from
// a dash and shield drop): pressing or releasing A, B, X, Y, L, R, Z or Start; an analog trigger
// crossing light shield either way; either stick leaving the deadzone on either axis; the control
// stick reaching dash (x +-0.8), tap jump (y 0.6625) or crouch (y -0.7) range; the c-stick reaching a
// smash (x +-0.8, y +-0.6625). Moving back out of a range isn't sent; the real input brings that.
bool is_meaningful_change(const Pad& prev, const Pad& next) {
  if (((prev[0] ^ next[0]) & 0x1F) != 0 || ((prev[1] ^ next[1]) & 0x70) != 0) return true;
  for (int i = 6; i < 8; ++i)
    if ((prev[i] > TRIGGER_DEADZONE) != (next[i] > TRIGGER_DEADZONE)) return true;
  enum { X, Y, CX, CY };
  struct Range { int axis; bool (*inside)(float); };
  static const Range ranges[] = {
      {X, [](float v) { return std::fabs(v) >= 23.0f; }},
      {Y, [](float v) { return std::fabs(v) >= 23.0f; }},
      {X, [](float v) { return v >= 64.0f; }},
      {X, [](float v) { return v <= -64.0f; }},
      {Y, [](float v) { return v >= 53.0f; }},
      {Y, [](float v) { return v <= -56.0f; }},
      {CX, [](float v) { return std::fabs(v) >= 23.0f; }},
      {CY, [](float v) { return std::fabs(v) >= 23.0f; }},
      {CX, [](float v) { return v >= 64.0f; }},
      {CX, [](float v) { return v <= -64.0f; }},
      {CY, [](float v) { return v >= 53.0f; }},
      {CY, [](float v) { return v <= -53.0f; }},
  };
  const auto before = melee_sticks(prev), after = melee_sticks(next);
  for (const Range& r : ranges)
    if (!r.inside(before[r.axis]) && r.inside(after[r.axis])) return true;
  return false;
}

// ---------------------------------------------------------------- entry points
void set_transform(Transform t) { std::lock_guard<std::mutex> lk(g_mutex); g_transform = t; }

void start_game(const GameConfig& config) {
  std::lock_guard<std::mutex> lk(g_mutex);
  g_game.emplace(config);
  host::log("slippi: input suggestions %s (delay %u, controller %s)", config.enabled ? "on" : "off", (unsigned)config.delay,
            config.source_port >= 0 ? "on the GameCube adapter" : config.sample_port >= 0 ? "not on the GameCube adapter: sampled every millisecond"
                                                                                   : "not found, so none are sent");
}

void end_game() {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (g_game && g_game->config.enabled) {
    unsigned ignored = 0;
    for (const auto& r : g_game->remotes) ignored += r.ignored;
    // The ones counted while everyone else takes early inputs never went out: they get those instead.
    char held[96] = "";
    if (g_game->not_needed)
      std::snprintf(held, sizeof held, " (%u more not sent: the others take early inputs instead)", g_game->not_needed);
    host::log("slippi: input suggestions: %u sent%s, %u received%s", g_game->sent - std::min(g_game->sent, g_game->not_needed), held, g_game->received,
              ignored ? ", an opponent's were ignored for disagreeing with their inputs" : "");
  }
  g_game.reset();
}

void note_not_needed() {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (g_game) ++g_game->not_needed;
}

Stats stats() {
  std::lock_guard<std::mutex> lk(g_mutex);
  Stats s;
  if (!g_game) return s;
  s.sent = g_game->sent; s.received = g_game->received; s.sending = g_game->sending;
  for (const auto& r : g_game->remotes) s.any_ignored |= r.ignored;
  return s;
}

std::optional<Suggestion> on_adapter_report(const uint64_t poll_counts[4], const uint8_t report[ADAPTER_REPORT_SIZE]) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game || !g_game->can_send()) return std::nullopt;
  Game& g = *g_game;
  const int port = g.config.source_port;
  const uint64_t poll_count = poll_counts[port];
  // A poll already handled read this report or a newer one, and that input has been sent
  if (poll_count < g.handled_poll_count) return std::nullopt;
  // The game polled after this report was stored, so it is for the frame after that poll's, which
  // is only known once the poll is handled. Keep only the newest such report.
  if (poll_count > g.handled_poll_count) {
    g.has_pending = true;
    g.pending.poll_count = poll_count;
    g.pending.is_pad = false;
    std::memcpy(g.pending.report, report, ADAPTER_REPORT_SIZE);
    return std::nullopt;
  }
  const auto pad = transform(port, report);
  if (!pad) return std::nullopt;
  return g.suggest(*pad);
}

std::optional<Suggestion> on_sampled_pad(uint64_t poll_count, const Pad& pad) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game || !g_game->can_send() || g_game->config.sample_port < 0) return std::nullopt;
  Game& g = *g_game;
  if (poll_count < g.handled_poll_count) return std::nullopt;
  if (poll_count > g.handled_poll_count) {   // for the frame after a poll not handled yet: keep the newest
    g.has_pending = true;
    g.pending.poll_count = poll_count;
    g.pending.is_pad = true;
    g.pending.pad = pad;
    return std::nullopt;
  }
  return g.suggest(pad);
}

int sample_port() {
  std::lock_guard<std::mutex> lk(g_mutex);
  return g_game && g_game->sending ? g_game->config.sample_port : -1;
}

std::optional<Suggestion> on_local_frame(const LocalFrame& info) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game) return std::nullopt;
  Game& g = *g_game;
  if (info.has_poll) { g.has_handled = true; g.handled_poll_count = info.poll_count; }
  // A skipped frame is polled again. An advanced frame runs on this frame's poll, so the next poll is
  // for the frame after it. Otherwise the next poll is for the following frame.
  g.next_poll_frame = info.is_skip ? info.frame : info.is_advancing ? info.frame + 2 : info.frame + 1;
  if (!info.is_skip) { g.has_communicated = true; g.last_communicated = info.sent_pad; }

  // Release a report stored after this frame's poll, now that its frame is known
  std::optional<Pad> candidate;
  if (g.has_pending && g.has_handled) {
    if (g.pending.poll_count > g.handled_poll_count) {
      // Yet another poll is in flight
    } else {
      if (g.pending.poll_count == g.handled_poll_count)
        candidate = g.pending.is_pad ? std::optional<Pad>(g.pending.pad) : transform(g.config.source_port, g.pending.report);
      g.has_pending = false;
    }
  }
  // The skipped frame's input was never sent, so it is news if it differs from what was
  if (!candidate && info.is_skip) candidate = info.sent_pad;
  if (candidate && g.can_send()) return g.suggest(*candidate);
  return std::nullopt;
}

void on_remote_suggestion(int remote_idx, int32_t target_frame, uint32_t seq, const uint8_t pad[PAD_SIZE]) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game || remote_idx < 0 || remote_idx >= (int)g_game->remotes.size()) return;
  Pad p; std::memcpy(p.data(), pad, PAD_SIZE);
  ++g_game->received;
  g_game->remotes[remote_idx].on_suggestion(target_frame, seq, p);
}

void on_remote_input(int remote_idx, int32_t frame, const uint8_t pad[PAD_SIZE]) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game || remote_idx < 0 || remote_idx >= (int)g_game->remotes.size()) return;
  Pad p; std::memcpy(p.data(), pad, PAD_SIZE);
  Remote& r = g_game->remotes[remote_idx];
  if (r.on_real_input(frame, p))
    host::log("slippi: ignoring player %u's input suggestions for the rest of the game from frame %d: they kept disagreeing with their inputs",
              (unsigned)r.port + 1, frame);
}

void reset_remote(int remote_idx) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game || remote_idx < 0 || remote_idx >= (int)g_game->remotes.size()) return;
  Remote& r = g_game->remotes[remote_idx];
  r = Remote(r.port);
}

void fill_predictions(int remote_idx, int32_t latest_frame, bool is_disconnected, const uint8_t latest[REPORT_SIZE],
                      uint8_t out[PREDICTED_FRAME_COUNT * REPORT_SIZE]) {
  for (int k = 0; k < PREDICTED_FRAME_COUNT; ++k) std::memcpy(out + k * REPORT_SIZE, latest, REPORT_SIZE);
  std::lock_guard<std::mutex> lk(g_mutex);
  if (!g_game || !g_game->config.enabled || is_disconnected) return;
  if (remote_idx < 0 || remote_idx >= (int)g_game->remotes.size()) return;
  g_game->remotes[remote_idx].fill(latest_frame, latest, out);
}

}  // namespace slippi::suggestions
