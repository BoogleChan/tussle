// Cosmetics > Audio, the player's songs on this PC (library.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "library.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <thread>

#include <nlohmann/json.hpp>

#include "hps_file.h"
#include "loudness.h"
#include "sound_file.h"

namespace cosmetics_audio::library {
namespace {
namespace fs = std::filesystem;

struct Job { bool add = false; std::string path, id, name; bool read = false; };

std::mutex g_mutex;                       // everything below
fs::path g_folder;
std::map<std::string, Song> g_songs;
std::atomic<uint64_t> g_generation{1};
std::deque<Job> g_jobs;
std::vector<Done> g_done;
Status g_status;
std::condition_variable g_wake, g_idle;
std::thread g_thread;
bool g_quit = false;
std::atomic<bool> g_cancel{false};        // the job running is given up
std::shared_ptr<const Sound> g_sound;     // read()'s

// Beside it first, then in its place: a write cut short leaves the old file.
bool write_file(const fs::path& to, const void* data, size_t size) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  fs::path tmp = to;
  tmp += ".new";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f.write((const char*)data, (std::streamsize)size);
    f.flush();
    if (!f) { f.close(); fs::remove(tmp, ec); return false; }
  }
  fs::rename(tmp, to, ec);
  if (ec) { std::error_code ec2; fs::remove(tmp, ec2); }
  return !ec;
}
bool read_file(const fs::path& from, std::vector<uint8_t>& out, uint64_t most) {
  std::error_code ec;
  const uint64_t size = fs::file_size(from, ec);
  if (ec || size == 0 || size > most) return false;
  std::ifstream f(from, std::ios::binary);
  out.resize((size_t)size);
  f.read((char*)out.data(), (std::streamsize)size);
  return (uint64_t)f.gcount() == size;
}

// A name the menu's letters can write: plain letters, at most kNameMost, never empty.
std::string clean_name(const std::string& s) {
  std::string out;
  for (unsigned char ch : s) {
    char k = ch == '_' ? ' ' : (char)ch;
    if (ch < 32 || ch > 126 || k == '"' || k == '\\') continue;
    if (k == ' ' && (out.empty() || out.back() == ' ')) continue;
    if (out.size() < kNameMost) out += k;
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out.empty() ? std::string("Song") : out;
}
std::string new_id() {
  std::random_device rd;
  static const char kLetters[] = "0123456789abcdefghijklmnopqrstuvwxyz";
  std::string s;
  for (int i = 0; i < 12; ++i) s += kLetters[rd() % 36u];
  return s;
}
bool good_id(const std::string& id) {
  if (id.empty() || id.size() > 32) return false;
  for (char ch : id) if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z'))) return false;
  return true;
}

std::string to_json(const Song& s) {
  nlohmann::json j;
  j["name"] = s.name; j["kind"] = s.kind; j["from"] = s.from; j["from_bytes"] = s.from_bytes;
  j["level"] = s.level; j["loop"] = s.loop; j["volume"] = s.volume; j["cut"] = s.cut;
  j["loop_start"] = s.loop_start; j["loop_end"] = s.loop_end;
  j["stale"] = s.stale; j["source_samples"] = s.source_samples; j["samples"] = s.samples; j["loop_at"] = s.loop_at;
  j["lufs"] = s.lufs; j["gain_db"] = s.gain_db; j["bytes"] = s.bytes;
  std::string wave;
  static const char kHex[] = "0123456789abcdef";
  for (uint8_t v : s.wave) { wave += kHex[v >> 4]; wave += kHex[v & 15]; }
  j["wave"] = wave;
  return j.dump(1, ' ', false, nlohmann::json::error_handler_t::replace);
}
// A file anyone may have written: every field checked, anything odd left at its default.
bool from_json(const std::string& text, Song& s) {
  const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
  if (!j.is_object()) return false;
  const auto str = [&](const char* k, std::string& v, size_t most) { const auto it = j.find(k); if (it != j.end() && it->is_string()) { v = it->get<std::string>(); if (v.size() > most) v.resize(most); } };
  const auto num = [&](const char* k, double low, double high, double otherwise) {
    const auto it = j.find(k);
    if (it == j.end() || !it->is_number()) return otherwise;
    const double v = it->get<double>();
    return std::isfinite(v) ? std::clamp(v, low, high) : otherwise;
  };
  const auto flag = [&](const char* k, bool otherwise) { const auto it = j.find(k); return it != j.end() && it->is_boolean() ? it->get<bool>() : otherwise; };
  std::string name;
  str("name", name, 64); s.name = clean_name(name);
  str("kind", s.kind, 8); str("from", s.from, 260);
  s.from_bytes = (uint64_t)num("from_bytes", 0, 1e12, 0);
  s.level = flag("level", true); s.loop = flag("loop", true); s.stale = flag("stale", false);
  s.volume = (int)num("volume", kVolumeLow, kVolumeHigh, 0);
  s.cut = (int)num("cut", 0, kCutMost, 0);
  s.loop_start = (uint32_t)num("loop_start", 0, (double)hps::kMaxSamples, 0);
  s.loop_end = (uint32_t)num("loop_end", 0, (double)hps::kMaxSamples, 0);
  s.source_samples = (uint32_t)num("source_samples", 0, (double)hps::kMaxSamples, 0);
  s.samples = (uint32_t)num("samples", 0, (double)hps::kMaxSamples + 64, 0);
  s.loop_at = (uint32_t)num("loop_at", 0, (double)kNoLoop, (double)kNoLoop);
  s.lufs = (float)num("lufs", -200, 20, 0); s.gain_db = (float)num("gain_db", -60, 60, 0);
  s.bytes = (uint64_t)num("bytes", 0, (double)hps::kMaxBytes, 0);
  std::string wave;
  str("wave", wave, (size_t)kWaveColumns * 2);
  s.wave.clear();
  const auto hex = [](char ch) { return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : 0; };
  for (size_t i = 0; i + 1 < wave.size(); i += 2) s.wave.push_back((uint8_t)(hex(wave[i]) << 4 | hex(wave[i + 1])));
  return true;
}
bool save_locked(const Song& s) {
  const std::string text = to_json(s);
  return write_file(g_folder / (s.id + ".json"), text.data(), text.size());
}

std::string with_commas(uint32_t v) {
  std::string s = std::to_string(v);
  for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
  return s;
}

// One job, start to end. Holds the lock only to read and to put back.
Done run(const Job& job) {
  Done done;
  done.added = job.add;
  done.read = job.read;
  done.name = job.name;
  fs::path folder;
  Song song;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    folder = g_folder;
    if (!job.add) {
      const auto it = g_songs.find(job.id);
      if (it == g_songs.end()) { done.error = "The song is gone."; return done; }
      song = it->second;
    }
  }
  const auto progress = [](int step, double low, double high) {
    return [step, low, high](double k) {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_status.step = step;
      g_status.progress = (float)(low + (high - low) * std::clamp(k, 0.0, 1.0));
      return !g_cancel.load();
    };
  };
  const fs::path source = job.add ? fs::u8path(job.path) : folder / (job.id + ".src");
  std::vector<uint8_t> bytes;
  {
    std::error_code ec;
    const uint64_t size = fs::file_size(source, ec);
    if (ec) { done.error = job.add ? "The file could not be opened." : "The file the song was made from is missing."; return done; }
    if (size > kSourceBytesMax) { done.error = "The file is larger than 400 MB."; return done; }
    if (!read_file(source, bytes, kSourceBytesMax)) { done.error = "The file could not be read."; return done; }
  }
  wav::Sound sound;
  std::string why;
  const sound::Kind kind = sound::kind_of(bytes.data(), bytes.size());
  if (!sound::read(bytes.data(), bytes.size(), sound, &why) || sound.left.empty() || sound.rate == 0) {
    done.error = kind == sound::Kind::Unknown ? "It is not a kind of song file this reads." : "It could not be read: " + (why.empty() ? std::string("the file is damaged") : why) + ".";
    return done;
  }
  const double seconds = (double)sound.left.size() / sound.rate;
  if (seconds * 32000.0 > (double)hps::kMaxSamples) { done.error = "It is longer than 20 minutes."; return done; }
  {
    char text[64];
    std::snprintf(text, sizeof text, "%s Hz, %d:%02d", with_commas(sound.rate).c_str(), (int)seconds / 60, (int)seconds % 60);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_status.detail = text;
  }
  if (!progress(0, 0.0, 0.1)(1.0)) return done;
  if (job.add) {
    song.id = new_id();
    song.name = clean_name(job.name);
    song.kind = sound::name_of(kind);
    song.from = source.filename().u8string();
    song.from_bytes = bytes.size();
    const double to_game = 32000.0 / sound.rate;
    if (sound.loop_start != hps::kNoLoop) {   // the file's own loop
      song.loop_start = (uint32_t)std::llround((double)sound.loop_start * to_game);
      if (sound.loop_end != hps::kNoLoop && sound.loop_end > sound.loop_start) song.loop_end = (uint32_t)std::llround((double)sound.loop_end * to_game);
    }
    if (!write_file(folder / (song.id + ".src"), bytes.data(), bytes.size())) { done.error = "It could not be saved: is the disk full?"; return done; }
  }
  done.id = song.id;
  done.name = song.name;
  std::vector<uint8_t>().swap(bytes);
  // How loud it is, and what brings it to the game's level without pushing its loudest sample past full scale.
  double peak = 0.0;
  {
    std::vector<int16_t> l(sound.left.size()), r(sound.left.size());
    for (size_t i = 0; i < l.size(); ++i) {
      const float a = sound.left[i], b = i < sound.right.size() ? sound.right[i] : a;
      peak = std::max({peak, (double)std::fabs(a), (double)std::fabs(b)});
      l[i] = (int16_t)std::lround(std::clamp(a, -1.0f, 1.0f) * 32767.0f);
      r[i] = (int16_t)std::lround(std::clamp(b, -1.0f, 1.0f) * 32767.0f);
    }
    song.lufs = (float)loudness::measure(l, r, sound.rate);
  }
  double gain = 1.0;
  if (song.level) {
    gain = loudness::gain_to_game(song.lufs);
    if (peak > 0.0 && gain * peak > 1.0) gain = std::max(1.0 / peak, std::min(gain, 1.0));   // louder only as far as it stays clean
  }
  gain *= std::pow(10.0, song.volume / 20.0);
  song.gain_db = (float)(20.0 * std::log10(std::max(gain, 1e-6)));
  sound.loop_start = sound.loop_end = hps::kNoLoop;   // the song's own settings say where it loops
  hps::Pcm pcm = wav::to_game(sound, gain, false, progress(1, 0.1, job.read ? 0.9 : 0.4));
  if (pcm.left.empty()) { if (!g_cancel.load()) done.error = "It could not be changed to the game's rate."; return done; }
  std::vector<float>().swap(sound.left);
  std::vector<float>().swap(sound.right);
  song.source_samples = (uint32_t)pcm.size();
  if (job.read) {   // the loop editor's: the sound itself, nothing written
    auto out = std::make_shared<Sound>();
    out->id = song.id;
    out->frames = pcm.size();
    out->stereo.resize(out->frames * 2);
    out->low.assign((out->frames + Sound::kBucket - 1) / Sound::kBucket, 32767);
    out->high.assign(out->low.size(), -32768);
    for (size_t i = 0; i < out->frames; ++i) {
      const int16_t l = pcm.left[i], r = pcm.right[i];
      out->stereo[i * 2] = l; out->stereo[i * 2 + 1] = r;
      int16_t& lo = out->low[i / Sound::kBucket];
      int16_t& hi = out->high[i / Sound::kBucket];
      lo = std::min({lo, l, r}); hi = std::max({hi, l, r});
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sound = std::move(out);
    return done;
  }
  // Where it ends: the cut, and the loop's end when it loops. Something is always left.
  size_t end = pcm.size();
  const size_t cut = (size_t)song.cut * 3200u;
  end = end > cut + kShortest ? end - cut : std::min<size_t>(end, kShortest);
  if (song.loop_end > 0 && song.loop_end < end && song.loop_end > song.loop_start) end = std::max<size_t>(song.loop_end, 64);
  pcm.left.resize(end);
  pcm.right.resize(end);
  pcm.loop_start = song.loop ? (song.loop_start + 56 < end ? song.loop_start : 0) : hps::kNoLoop;
  song.wave.assign((size_t)kWaveColumns, 0);
  for (size_t i = 0; i < end; ++i) {
    const int v = std::max(std::abs((int)pcm.left[i]), std::abs((int)pcm.right[i])) >> 7;
    uint8_t& col = song.wave[i * (size_t)kWaveColumns / end];
    if (v > col) col = (uint8_t)std::min(v, 255);
  }
  size_t lead = 0;
  const hps::File file = hps::encode(pcm, &lead, progress(2, 0.4, 1.0));
  if (file.blocks.empty()) { if (!g_cancel.load()) done.error = "It could not be written in the game's format."; return done; }
  const std::vector<uint8_t> out = hps::write(file);
  if (out.empty() || out.size() > hps::kMaxBytes) { done.error = "The song would be larger than 64 MB."; return done; }
  if (!write_file(folder / (song.id + ".hps"), out.data(), out.size())) { done.error = "It could not be saved: is the disk full?"; return done; }
  song.samples = (uint32_t)(end + lead);
  song.loop_at = song.loop ? (uint32_t)(pcm.loop_start + lead) : kNoLoop;
  song.bytes = out.size();
  song.stale = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (folder != g_folder) { done.error = "The folder changed."; return done; }
    const auto it = g_songs.find(song.id);
    if (!job.add && it == g_songs.end()) { done.error = "The song is gone."; return done; }   // deleted meanwhile
    if (it != g_songs.end()) {   // what the menu changed while this ran stays, and asks for another pass
      const Song& now = it->second;
      const bool same = now.level == song.level && now.loop == song.loop && now.volume == song.volume && now.cut == song.cut && now.loop_start == song.loop_start && now.loop_end == song.loop_end;
      song.name = now.name; song.level = now.level; song.loop = now.loop; song.volume = now.volume; song.cut = now.cut;
      song.loop_start = now.loop_start; song.loop_end = now.loop_end;
      song.stale = !same;
    }
    g_songs[song.id] = song;
    if (!save_locked(song)) done.error = "It could not be saved: is the disk full?";
    done.name = song.name;
  }
  return done;
}

void worker() {
  std::unique_lock<std::mutex> lock(g_mutex);
  for (;;) {
    g_wake.wait(lock, [] { return g_quit || !g_jobs.empty(); });
    if (g_quit) return;
    const Job job = g_jobs.front();
    g_jobs.pop_front();
    g_status = Status();
    g_status.busy = true;
    g_status.waiting = (int)g_jobs.size();
    g_status.name = job.name;
    g_status.adding = job.add;
    g_status.reading = job.read;
    g_cancel.store(false);
    lock.unlock();
    Done done;
    try { done = run(job); }
    catch (const std::bad_alloc&) { done = Done(); done.added = job.add; done.read = job.read; done.name = job.name; done.error = "There is not enough memory for it."; }
    catch (...) { done = Done(); done.added = job.add; done.read = job.read; done.name = job.name; done.error = "It could not be read."; }
    lock.lock();
    const bool given_up = g_cancel.load();
    if ((given_up || !done.error.empty()) && job.add && !done.id.empty()) {   // nothing of a song that failed stays
      std::error_code ec;
      for (const char* ext : {".src", ".hps", ".json"}) fs::remove(g_folder / (done.id + ext), ec);
      g_songs.erase(done.id);
      done.id.clear();
    }
    if (!given_up) g_done.push_back(done);
    g_status = Status();
    g_status.waiting = (int)g_jobs.size();
    ++g_generation;
    if (g_jobs.empty()) g_idle.notify_all();
  }
}
void queue_locked(Job job) {
  g_jobs.push_back(std::move(job));
  g_status.waiting = (int)g_jobs.size() - (g_status.busy ? 0 : 1);
  if (!g_thread.joinable()) { g_quit = false; g_thread = std::thread(worker); }
  g_wake.notify_all();
}
bool song_ext(const fs::path& p) {
  std::string e = p.extension().u8string();
  for (char& ch : e) ch = (char)std::tolower((unsigned char)ch);
  return e == ".wav" || e == ".mp3" || e == ".ogg" || e == ".flac" || e == ".hps" || e == ".brstm" || e == ".bcstm" || e == ".bfstm" || e == ".nus3audio" || e == ".lopus";
}
struct AtExit { ~AtExit() { close(); } } g_at_exit;
}  // namespace

void open(const std::string& folder) {
  close();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = fs::u8path(folder);
  g_songs.clear();
  g_done.clear();
  std::error_code ec;
  fs::create_directories(g_folder, ec);
  for (fs::directory_iterator it(g_folder, ec), end; !ec && it != end && g_songs.size() < kMost; it.increment(ec)) {
    std::error_code ec2;
    if (it->path().extension() != ".json" || fs::file_size(it->path(), ec2) > 65536 || ec2) continue;
    Song s;
    s.id = it->path().stem().u8string();
    if (!good_id(s.id) || !fs::exists(g_folder / (s.id + ".hps"), ec2)) continue;
    std::ifstream f(it->path(), std::ios::binary);
    if (!from_json(std::string(std::istreambuf_iterator<char>(f), {}), s)) continue;
    g_songs[s.id] = std::move(s);
  }
  g_sound.reset();
  for (const auto& s : g_songs)
    if (s.second.stale) queue_locked({false, {}, s.first, s.second.name});
  ++g_generation;
}
std::string import_folder() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_folder.empty()) return {};
  const fs::path p = g_folder.parent_path() / "import";
  std::error_code ec;
  fs::create_directories(p, ec);
  return p.u8string();
}
std::vector<Song> list() {
  std::vector<Song> out;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const auto& s : g_songs) out.push_back(s.second);
  }
  const auto lower = [](std::string s) { for (char& ch : s) ch = (char)std::tolower((unsigned char)ch); return s; };
  std::stable_sort(out.begin(), out.end(), [&](const Song& a, const Song& b) { const std::string x = lower(a.name), y = lower(b.name); return x != y ? x < y : a.id < b.id; });
  return out;
}
size_t count() { std::lock_guard<std::mutex> lock(g_mutex); return g_songs.size(); }
bool find(const std::string& id, Song& out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_songs.find(id);
  if (it == g_songs.end()) return false;
  out = it->second;
  return true;
}
std::string hps_path(const std::string& id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return good_id(id) && !g_folder.empty() ? (g_folder / (id + ".hps")).u8string() : std::string();
}
bool set(const Song& s) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_songs.find(s.id);
  if (it == g_songs.end()) return false;
  Song& now = it->second;
  const int volume = std::clamp(s.volume, kVolumeLow, kVolumeHigh), cut = std::clamp(s.cut, 0, kCutMost);
  if (now.level != s.level || now.loop != s.loop || now.volume != volume || now.cut != cut || now.loop_start != s.loop_start || now.loop_end != s.loop_end) now.stale = true;
  now.name = clean_name(s.name);
  now.level = s.level; now.loop = s.loop; now.volume = volume; now.cut = cut;
  now.loop_start = s.loop_start; now.loop_end = s.loop_end;
  ++g_generation;
  return save_locked(now);
}
bool remove(const std::string& id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_songs.erase(id)) return false;
  std::error_code ec;
  for (const char* ext : {".json", ".hps", ".src"}) fs::remove(g_folder / (id + ext), ec);
  ++g_generation;
  return true;
}
uint64_t generation() { return g_generation.load(); }

bool add(const std::string& path) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_folder.empty() || g_songs.size() + g_jobs.size() >= kMost) return false;
  queue_locked({true, path, {}, clean_name(fs::u8path(path).stem().u8string())});
  return true;
}
bool write(const std::string& id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_songs.find(id);
  if (it == g_songs.end()) return false;
  for (const Job& j : g_jobs) if (!j.add && !j.read && j.id == id) return true;   // already waiting
  queue_locked({false, {}, id, it->second.name});
  return true;
}
bool read(const std::string& id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_songs.find(id);
  if (it == g_songs.end()) return false;
  g_sound.reset();
  queue_locked({false, {}, id, it->second.name, true});
  return true;
}
std::shared_ptr<const Sound> sound() { std::lock_guard<std::mutex> lock(g_mutex); return g_sound; }
void forget() { std::lock_guard<std::mutex> lock(g_mutex); g_sound.reset(); }
Status status() { std::lock_guard<std::mutex> lock(g_mutex); return g_status; }
std::vector<Done> take_done() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Done> out;
  out.swap(g_done);
  return out;
}
void wait() {
  std::unique_lock<std::mutex> lock(g_mutex);
  g_idle.wait(lock, [] { return g_jobs.empty() && !g_status.busy; });
}
void close() {
  std::thread t;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_quit = true;
    g_cancel.store(true);
    g_jobs.clear();
    t.swap(g_thread);
    g_wake.notify_all();
  }
  if (t.joinable()) t.join();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_quit = false;
  g_cancel.store(false);
  g_status = Status();
  g_idle.notify_all();
}

std::vector<Waiting> waiting() {
  const std::string folder = import_folder();
  std::vector<Waiting> out;
  if (folder.empty()) return out;
  std::error_code ec;
  for (fs::directory_iterator it(fs::u8path(folder), ec), end; !ec && it != end && out.size() < 200; it.increment(ec)) {
    std::error_code ec2;
    if (!it->is_regular_file(ec2) || !song_ext(it->path())) continue;
    Waiting w;
    w.name = it->path().filename().u8string();
    w.path = it->path().u8string();
    w.bytes = fs::file_size(it->path(), ec2);
    out.push_back(std::move(w));
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (Waiting& w : out)
      for (const auto& s : g_songs) if (s.second.from == w.name && s.second.from_bytes == w.bytes) { w.fresh = false; break; }
  }
  std::sort(out.begin(), out.end(), [](const Waiting& a, const Waiting& b) { return a.name < b.name; });
  return out;
}

}  // namespace cosmetics_audio::library
