// Port of Slippi's jukebox (Rust, hps_decode 0.3.0) onto the host audio mixer: the disc's own
// HPS tracks, nothing else.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "test_env.h"
#include "jukebox.h"
#include "host.h"
#include "audio_sinc.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

namespace slippi::jukebox {
namespace {
constexpr uint32_t OUTPUT_RATE = 32000;
std::atomic<uint32_t> g_output_rate{OUTPUT_RATE};
// The console's own level for a streamed song (synth.c, lbaudio_ax.c): stream volume 254/255 x music
// group volume 254/255 (32510 of 32768) x the centre-pan level each of the stereo stream's two voices
// gets (23124 left, 23215 right, of 32768). Measured against our AX path and the real DSP (LLE) within
// 0.04 dB. Slippi's jukebox constant 0.8 played the music 1.16 dB (left) / 1.12 dB (right) louder.
constexpr double CONSOLE_GAIN[2] = {32510.0 / 32768.0 * 23124.0 / 32768.0,    // 0.700133
                                    32510.0 / 32768.0 * 23215.0 / 32768.0};   // 0.702887

struct Song {
  std::vector<float> samples;   // native-rate PCM in 16-bit sample units; no integer rounding after decode
  uint32_t rate = OUTPUT_RATE;
  host::audio_resampling::SincTable filter;   // prepared by the decoder before publication
  size_t loop_frame = SIZE_MAX;   // frame index the song restarts at, or SIZE_MAX for one-shot
  size_t position = 0;            // frames played
  double phase = 0.0;            // fractional input sample when the endpoint runs above 32 kHz
  bool looped = false;
  double level = 0.0;            // smoothed fade level, 0 to 1
  bool from_file = false;        // start_file's: the mixer reports where it is (file_position)
  std::shared_ptr<const std::vector<float>> lent;   // start_sound's: these samples instead, up to lent_end frames
  size_t lent_end = 0;
  std::shared_ptr<Song> next;    // after(): starts when this one has played to its end
};

constexpr double FADE_STEP = 1.0 / (0.030 * OUTPUT_RATE);   // 30 ms fades on start, stop and swap
constexpr double GAIN_SMOOTH = 1.0 / (0.010 * OUTPUT_RATE); // volume changes glide over about 10 ms

std::mutex g_mutex;
std::shared_ptr<Song> g_song;     // replaced atomically under the mutex; the mixer holds a copy
std::shared_ptr<Song> g_fading;   // the previous song, fading out after a stop or a swap
double g_gain_now = -1.0;         // smoothed output gain (mixer thread only)
std::atomic<uint32_t> g_song_generation{0};
std::atomic<uint64_t> g_current{0};   // the last start_song: offset << 32 | size (0: stopped)   // a stop() or a newer start_song() cancels an in-flight decode
std::atomic<int> g_melee_volume{254}, g_user_volume{100};
std::atomic<bool> g_paused{false};          // set_paused: the song holds where it is
std::atomic<double> g_file_position{-1.0};   // seconds into start_file's song while it plays; -1 otherwise
// replace(): the song the game asks for by `from`, played from somewhere else instead.
struct Replacement { uint32_t from = 0; std::string path; uint32_t offset = 0, size = 0; bool on = false, once = false; };
std::mutex g_replace_mutex;
Replacement g_replace;
struct After { uint32_t from = 0; std::string path; bool on = false; } g_after;   // after(): under g_replace_mutex
// hold(): the song at `from` waits to start until release() or the deadline (the room's pick is on its way).
std::condition_variable g_hold_wake;
uint32_t g_hold_from = 0;
bool g_hold_on = false;
std::chrono::steady_clock::time_point g_hold_until;

uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
int16_t be16(const uint8_t* p) { return (int16_t)((p[0] << 8) | p[1]); }

// Decodes one channel's DSP-ADPCM frames (8 bytes: header + 7 data bytes = 14 samples).
void decode_frames(const uint8_t* data, size_t frames, int16_t hist1, int16_t hist2, const int16_t coef[16], std::vector<int16_t>& out) {
  static const int8_t nibble_to_i8[16] = {0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1};
  for (size_t f = 0; f < frames; ++f) {
    const uint8_t* frame = data + f * 8;
    int scale = 1 << (frame[0] & 0xF);
    int ci = (frame[0] >> 4) & 7;
    int c1 = coef[ci * 2], c2 = coef[ci * 2 + 1];
    for (int b = 1; b < 8; ++b) {
      for (int n = 0; n < 2; ++n) {
        int nib = nibble_to_i8[n == 0 ? (frame[b] >> 4) & 0xF : frame[b] & 0xF];
        int32_t s = (((nib * scale) << 11) + 1024 + (c1 * hist1 + c2 * hist2)) >> 11;
        int16_t sample = (int16_t)std::clamp(s, -32768, 32767);
        hist2 = hist1; hist1 = sample;
        out.push_back(sample);
      }
    }
  }
}

std::shared_ptr<Song> decode_hps(const std::vector<uint8_t>& file) {
  if (file.size() < 0x80 || std::memcmp(file.data(), " HALPST\0", 8) != 0) { host::log("jukebox: not an HPS file"); return nullptr; }
  uint32_t rate = be32(file.data() + 8), channels = be32(file.data() + 12);
  if (channels != 2) { host::log("jukebox: %u channels unsupported", channels); return nullptr; }
  // Refuse damaged rates, including ones that would require an unbounded filter. 0 means 32 kHz.
  if (rate != 0 && (rate < 8000 || rate > 384000)) { host::log("jukebox: %u Hz unsupported", rate); return nullptr; }
  int16_t coef[2][16];
  for (int ch = 0; ch < 2; ++ch) {
    const uint8_t* info = file.data() + 0x10 + ch * 0x38;
    for (int k = 0; k < 16; ++k) coef[ch][k] = be16(info + 0x10 + k * 2);
  }
  // Blocks: length, (unused), next offset, two decoder states (8 bytes each), pad, then frames.
  struct Block { uint32_t offset, next; std::vector<int16_t> pcm; };
  std::vector<Block> blocks;
  std::vector<int16_t> left, right;
  uint32_t off = 0x80;
  // The lengths and offsets are the file's own, so they are checked in 64 bits (a 32-bit sum wraps
  // and passes). Blocks do not overlap in a real song, so one holds at most size / 0x20 blocks and
  // size bytes of frames: a file that chains past either is damaged, and what was read so far plays.
  const uint64_t size = file.size();
  const size_t max_blocks = (size_t)(size / 0x20);
  uint64_t budget = size;
  while ((uint64_t)off + 0x20 <= size && blocks.size() < max_blocks) {
    const uint8_t* b = file.data() + off;
    uint32_t len = be32(b), next = be32(b + 8);
    if (len > size - off - 0x20 || len > budget || (len % 8) != 0) break;
    budget -= len;
    int16_t h1l = be16(b + 0x0C + 2), h2l = be16(b + 0x0C + 4), h1r = be16(b + 0x14 + 2), h2r = be16(b + 0x14 + 4);
    size_t frames = len / 8, half = frames / 2;
    left.clear(); right.clear();
    decode_frames(b + 0x20, half, h1l, h2l, coef[0], left);
    decode_frames(b + 0x20 + half * 8, frames - half, h1r, h2r, coef[1], right);
    Block blk{off, next, {}};
    size_t n = std::min(left.size(), right.size());
    blk.pcm.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) { blk.pcm.push_back(left[i]); blk.pcm.push_back(right[i]); }
    blocks.push_back(std::move(blk));
    // The chain only moves forward (a next at or before this block is the loop point), so it ends.
    if (next == 0xFFFFFFFFu || next <= off || next >= size) break;
    off = next;
  }
  if (blocks.empty()) { host::log("jukebox: no blocks"); return nullptr; }
  auto song = std::make_shared<Song>();
  size_t loop_frame = SIZE_MAX, frame_index = 0;
  uint32_t loop_target = blocks.back().next;
  for (auto& blk : blocks) {
    if (blk.offset == loop_target) loop_frame = frame_index;
    frame_index += blk.pcm.size() / 2;
  }
  song->rate = rate ? rate : OUTPUT_RATE;
  for (auto& blk : blocks) song->samples.insert(song->samples.end(), blk.pcm.begin(), blk.pcm.end());
  song->loop_frame = loop_frame;
  song->filter.build(g_output_rate.load(), song->rate);
  host::log("jukebox: song %u Hz, %zu frames, %s", rate, song->samples.size() / 2, song->loop_frame == SIZE_MAX ? "no loop" : "loops");
  return song;
}

// A song file of the player's, read and decoded. Null: it could not be.
std::shared_ptr<Song> decode_file(const std::string& path) {
  std::error_code ec;
  const std::filesystem::path p = std::filesystem::u8path(path);
  const uint64_t size = std::filesystem::file_size(p, ec);
  if (ec || size == 0 || size > 64u * 1024 * 1024) return nullptr;
  std::vector<uint8_t> file((size_t)size);
  std::ifstream f(p, std::ios::binary);
  f.read((char*)file.data(), (std::streamsize)size);
  if ((uint64_t)f.gcount() != size) return nullptr;
  return decode_hps(file);
}

// Starts `song` as the one playing, unless another song has been asked for since `generation`.
void publish_song(const std::shared_ptr<Song>& song, uint32_t generation) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (g_song_generation.load() != generation) return;
  if (!song) g_paused.store(false);
  if (song) song->filter.build(g_output_rate.load(), song->rate);
  if (g_song) g_fading = g_song;   // the old song fades out while the new one fades in
  else if (song && !song->lent && !g_paused.load()) song->level = 1.0;   // nothing playing: start as the console does, at full level (a part of a song fades in: it may start anywhere)
  g_song = song;
}
}  // namespace

// The disc read and HPS decode (tens of ms for a full track) run on a worker: music start time
// is not part of the deterministic simulation, and the game's own audio must not hitch for it.
void start_song(uint32_t disc_offset, uint32_t size) {
  host::SimCostScope cost(host::SIM_JUKEBOX);
  if (size == 0 || size > 64u * 1024 * 1024) { host::log("jukebox: bad song size %u", size); return; }
  const uint32_t generation = ++g_song_generation;
  g_paused.store(false);
  g_current.store((uint64_t)disc_offset << 32 | size);
  std::thread([disc_offset, size, generation] { host::optional_work("jukebox", [&] {
    // MELEE_TEST_JUKEBOX_OOM (tests only, hidden runs): every song load runs out of memory.
    if (std::getenv("MELEE_NO_GC_ADAPTER") && host::test_env::getenv("MELEE_TEST_JUKEBOX_OOM")) throw std::bad_alloc();
    // The player's own choice for this song (Cosmetics > Audio's lists): a file of theirs, or another of the disc's songs.
    // In a room that shares its songs the choice is the owner's, a moment away: the song waits for it, a little.
    Replacement r;
    After then;
    {
      std::unique_lock<std::mutex> lk(g_replace_mutex);
      g_hold_wake.wait_until(lk, g_hold_until, [&] { return !(g_hold_on && g_hold_from == disc_offset) || g_song_generation.load() != generation; });
      if (g_hold_on && g_hold_from == disc_offset) g_hold_on = false;   // waited it out
      if (g_song_generation.load() != generation) return;               // another song was asked for meanwhile
      if (g_replace.on && g_replace.from == disc_offset) r = g_replace;
      if (g_after.on && g_after.from == disc_offset) then = g_after;
    }
    // The Results list's song, made ready while this one plays, to start the moment it ends.
    const auto play = [&](const std::shared_ptr<Song>& song) {
      publish_song(song, generation);
      if (!song || !then.on || song->loop_frame != SIZE_MAX) return;
      const std::shared_ptr<Song> next = decode_file(then.path);
      if (next) next->filter.build(g_output_rate.load(), next->rate);
      host::log(next ? "jukebox: one of the player's songs follows it" : "jukebox: the song to follow it could not be read");
      std::lock_guard<std::mutex> lk(g_mutex);
      if (g_song == song) song->next = next;   // (still the one playing)
    };
    if (r.on && !r.path.empty()) {
      std::vector<uint8_t> own;
      std::error_code ec;
      const std::filesystem::path p = std::filesystem::u8path(r.path);
      const uint64_t own_size = std::filesystem::file_size(p, ec);
      if (!ec && own_size > 0 && own_size <= 64u * 1024 * 1024) {
        std::ifstream f(p, std::ios::binary);
        own.resize((size_t)own_size);
        f.read((char*)own.data(), (std::streamsize)own_size);
        if ((uint64_t)f.gcount() == own_size)
          if (const std::shared_ptr<Song> song = decode_hps(own)) { if (r.once) song->loop_frame = SIZE_MAX; host::log("jukebox: the player's own song in its place"); play(song); return; }
      }
      host::log("jukebox: the player's song could not be read: the game's own plays");
    }
    uint32_t from = disc_offset, length = size;
    if (r.on && r.path.empty() && r.size > 0 && r.size <= 64u * 1024 * 1024) { from = r.offset; length = r.size; }
    std::vector<uint8_t> file(length);
    if (!host::disc_read(from, file.data(), length)) { host::log("jukebox: cannot read song at %08X", from); return; }
    play(decode_hps(file));
  }); }).detach();
}
// A song file of the player's own (Cosmetics > Audio's Play). The game's song is not forgotten: current_song() still
// names it, so the caller can put it back.
void start_file(const std::string& path) {
  const uint32_t generation = ++g_song_generation;
  g_paused.store(false);
  std::thread([path, generation] { host::optional_work("jukebox", [&] {
    std::vector<uint8_t> file;
    {
      std::error_code ec;
      const std::filesystem::path p = std::filesystem::u8path(path);
      const uint64_t size = std::filesystem::file_size(p, ec);
      if (ec || size == 0 || size > 64u * 1024 * 1024) { host::log("jukebox: cannot read the song file (%llu bytes)", (unsigned long long)size); return; }
      std::ifstream f(p, std::ios::binary);
      file.resize((size_t)size);
      f.read((char*)file.data(), (std::streamsize)size);
      if ((uint64_t)f.gcount() != size) { host::log("jukebox: the song file was cut short"); return; }
    }
    const std::shared_ptr<Song> song = decode_hps(file);
    if (song) song->from_file = true;
    publish_song(song, generation);
  }); }).detach();
}
// Sound the caller keeps (the loop editor's): from `start`, to `end`, then back to `loop` again and again.
void start_sound(std::shared_ptr<const std::vector<float>> stereo, size_t start, size_t end, size_t loop) {
  const uint32_t generation = ++g_song_generation;
  g_paused.store(false);
  if (!stereo || stereo->size() < 2) return;
  auto song = std::make_shared<Song>();
  song->lent_end = std::min(end, stereo->size() / 2);
  song->lent = std::move(stereo);
  song->loop_frame = loop < song->lent_end ? loop : SIZE_MAX;
  song->position = std::min(start, song->lent_end - 1);
  song->from_file = true;
  publish_song(song, generation);
}
void set_paused(bool paused) { g_paused.store(paused); }
bool sounding() {
  std::lock_guard<std::mutex> lk(g_mutex);
  return g_fading || (g_song && (!g_paused.load() || g_song->level > 0.0));
}
double file_position() { return g_file_position.load(std::memory_order_relaxed); }
void replace(uint32_t from_offset, const std::string& path, uint32_t disc_offset, uint32_t size, bool once) {
  std::lock_guard<std::mutex> lk(g_replace_mutex);
  g_replace.from = from_offset; g_replace.path = path; g_replace.offset = disc_offset; g_replace.size = size; g_replace.on = true; g_replace.once = once;
}
void replace_nothing() { std::lock_guard<std::mutex> lk(g_replace_mutex); g_replace = Replacement(); }
void after(uint32_t from_offset, const std::string& path) {
  std::lock_guard<std::mutex> lk(g_replace_mutex);
  g_after.from = from_offset; g_after.path = path; g_after.on = true;
}
void after_nothing() { std::lock_guard<std::mutex> lk(g_replace_mutex); g_after = After(); }
void hold(uint32_t from_offset, int milliseconds) {
  std::lock_guard<std::mutex> lk(g_replace_mutex);
  g_hold_from = from_offset;
  g_hold_on = true;
  g_hold_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::clamp(milliseconds, 0, 2000));
}
void release() {
  { std::lock_guard<std::mutex> lk(g_replace_mutex); g_hold_on = false; }
  g_hold_wake.notify_all();
}
void stop() {
  ++g_song_generation;
  g_paused.store(false);
  g_current.store(0);
  std::lock_guard<std::mutex> lk(g_mutex);
  if (g_song) g_fading = g_song;   // fades out over 30 ms instead of a hard cut
  g_song.reset();
}
void set_melee_volume(uint8_t volume) { g_melee_volume.store(volume); }
void set_user_volume(int percent) { g_user_volume.store(std::clamp(percent, 0, 100)); }
int user_volume() { return g_user_volume.load(); }
bool current_song(uint32_t* disc_offset, uint32_t* size) {
  const uint64_t c = g_current.load();
  *disc_offset = (uint32_t)(c >> 32);
  *size = (uint32_t)c;
  return *size != 0;
}
uint32_t song_generation() { return g_song_generation.load(); }

namespace {
// Adds one song into out[] (float accumulator). The fade level moves toward target at FADE_STEP per
// 32 kHz frame. Returns false when the song has ended or faded out.
bool render(Song& song, float* acc, size_t frames, double output_rate, uint32_t device_rate, double target, const double* gains) {
  const float* samples = song.lent ? song.lent->data() : song.samples.data();
  const size_t total = song.lent ? std::min(song.lent_end, song.lent->size() / 2) : song.samples.size() / 2;
  if (total == 0) return false;
  song.filter.build(device_rate, song.rate);
  const double step = (double)song.rate / output_rate;
  const double fade = FADE_STEP * OUTPUT_RATE / output_rate;
  const int half = song.filter.taps / 2;
  const size_t loop = song.loop_frame == SIZE_MAX ? total : std::min(song.loop_frame, total - 1);
  // Kernel taps see the loop as a continuous stream. Before the first loop, retain the intro;
  // after it, taps to the left of the loop point come from the tail, never from the intro again.
  const auto sample_at = [&](int64_t frame, int ch) -> double {
    if (loop < total && (frame >= (int64_t)total || (song.looped && frame < (int64_t)loop))) {
      const int64_t length = (int64_t)(total - loop);
      frame = (int64_t)loop + ((frame - (int64_t)loop) % length + length) % length;
    }
    if (frame < 0 || frame >= (int64_t)total) return 0.0;
    return samples[(size_t)frame * 2 + ch];
  };
  for (size_t i = 0; i < frames; ++i) {
    song.level += song.level < target ? std::min(fade, target - song.level) : -std::min(fade, song.level - target);
    if (song.position >= total) {
      if (song.loop_frame == SIZE_MAX) return false;
      song.position = loop + (song.position - total) % (total - loop);
      song.looped = true;
    }
    const double g = gains[i] * song.level;
    std::array<double, 2> value{};
    if (song.position >= (size_t)(half - 1) && song.position + half < total &&
        (!song.looped || song.position >= loop + half - 1)) {
      const float* base = samples + song.position * 2;
      value = song.filter.stereo(song.phase, [&](int offset) { return base + (ptrdiff_t)offset * 2; });
    } else {
      for (int ch = 0; ch < 2; ++ch)
        value[ch] = song.filter.sample(song.phase, [&](int offset) { return sample_at((int64_t)song.position + offset, ch); });
    }
    for (int ch = 0; ch < 2; ++ch) {
      acc[i * 2 + ch] += (float)(value[ch] * g * CONSOLE_GAIN[ch]);
    }
    song.phase += step;
    const size_t advance = (size_t)song.phase;
    song.phase -= advance;
    song.position += advance;
  }
  return target > 0.0 || song.level > 0.0;
}
}  // namespace

void set_output_rate(uint32_t rate) {
  g_output_rate.store(rate, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_song) g_song->filter.build(rate, g_song->rate);
  if (g_fading) g_fading->filter.build(rate, g_fading->rate);
}

void mix(float* out, size_t frames, double master, double output_rate, uint32_t device_rate) {
  output_rate = std::max(1.0, output_rate);
  if (!device_rate) device_rate = (uint32_t)std::lround(output_rate);
  g_output_rate.store(device_rate, std::memory_order_relaxed);
  std::shared_ptr<Song> song, fading;
  { std::lock_guard<std::mutex> lk(g_mutex); song = g_song; fading = g_fading; }
  if (!song || !song->from_file) g_file_position.store(-1.0, std::memory_order_relaxed);
  if (!song && !fading) { g_gain_now = -1.0; return; }
  const double target = (g_melee_volume.load() / 254.0) * (g_user_volume.load() / 100.0) * master;
  const double step = (double)OUTPUT_RATE / output_rate;
  if (g_gain_now < 0.0) g_gain_now = target;
  static thread_local std::vector<double> gains;
  static thread_local std::vector<float> acc;
  gains.resize(frames);
  acc.assign(frames * 2, 0.0f);
  const double glide = GAIN_SMOOTH * step;
  for (size_t i = 0; i < frames; ++i) {
    g_gain_now += (target - g_gain_now) * std::min(1.0, glide * 4.0);
    gains[i] = g_gain_now;
  }
  bool song_alive = true, fading_alive = true;
  if (song && g_paused.load()) {   // held: out over 30 ms, then it waits where it is
    if (song->level > 0.0) render(*song, acc.data(), frames, output_rate, device_rate, 0.0, gains.data());
  } else if (song) {
    song_alive = render(*song, acc.data(), frames, output_rate, device_rate, 1.0, gains.data());
  }
  if (song && song->from_file) g_file_position.store(song_alive ? (double)song->position / song->rate : -1.0, std::memory_order_relaxed);
  if (fading) fading_alive = render(*fading, acc.data(), frames, output_rate, device_rate, 0.0, gains.data());
  for (size_t i = 0; i < frames * 2; ++i)
    out[i] += acc[i];   // retain headroom and fractional samples until the final device conversion
  if (!song_alive || !fading_alive) {
    std::lock_guard<std::mutex> lk(g_mutex);
    if (!song_alive && g_song == song) {
      // Played to its end: the song set to follow it starts, at full level as a song starts on the console.
      g_song = song->next;
      if (g_song) { g_song->filter.build(device_rate, g_song->rate); g_song->level = 1.0; }
    }
    if (!fading_alive && g_fading == fading) g_fading.reset();
  }
}
// Legacy 16-bit output (WinMM and callers that explicitly request integer PCM).
void mix(int16_t* out, size_t frames, double master, double output_rate, uint32_t device_rate) {
  static thread_local std::vector<float> pcm;
  pcm.assign(out, out + frames * 2);
  mix(pcm.data(), frames, master, output_rate, device_rate);
  for (size_t i = 0; i < frames * 2; ++i)
    out[i] = (int16_t)std::lround(std::clamp((double)pcm[i], -32768.0, 32767.0));
}
}  // namespace slippi::jukebox
