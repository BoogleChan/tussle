// Sound effects: the game's banks read, a replacement made to fit (sfx.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "sfx.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#include "hps_file.h"
#include <nlohmann/json.hpp>

namespace cosmetics_audio::sfx {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
constexpr int kBanks = 55;
const char* const kBankFiles[kBanks] = {
    "main", "pokemon", "nr_title", "nr_select", "nr_1p", "nr_vs", "captain", "clink", "dk", "drmario", "falco", "fox", "gkoopa", "ice",
    "kirby", "koopa", "link", "luigi", "mario", "mars", "mewtwo", "ness", "peach", "pichu", "pikachu", "purin", "samus", "zs", "yoshi",
    "gw", "ganon", "emblem", "mhands", "kirbytm", "castle", "corneria", "greatbay", "kongo", "mutecity", "onett", "zebes", "garden",
    "klaid", "greens", "venom", "bigblue", "fourside", "pupupu", "pstadium", "1padv", "ending", "nr_name", "1pend", "last", "end"};
// A fighter (the game's number) and their bank; -1: none (Sheik is in Zelda's).
constexpr int kFighterBank[26] = {6, 8, 11, 29, 14, 15, 16, 17, 18, 19, 20, 21, 22, 24, 13, 25, 26, 28, 27, -1, 10, 7, 9, 31, 23, 30};
constexpr int kAnnouncerBanks[] = {51, 5, 3, 4, 2};
constexpr int kMenuSounds[] = {174, 173, 172, 175, 177, 193, 183, 184, 185, 186};

uint32_t be32(const Bytes& b, size_t at) { return at + 4 <= b.size() ? ((uint32_t)b[at] << 24) | ((uint32_t)b[at + 1] << 16) | ((uint32_t)b[at + 2] << 8) | b[at + 3] : 0u; }
int16_t be16s(const Bytes& b, size_t at) { return at + 2 <= b.size() ? (int16_t)((b[at] << 8) | b[at + 1]) : (int16_t)0; }

struct Channel { bool loops = false; uint32_t start = 0, end = 0; size_t entry = 0; };   // nibbles from the data's start; where its 0x40 is
struct Sample { uint32_t rate = 0; std::vector<Channel> ch; };
struct Bank {
  bool tried = false, ok = false;
  std::string path;
  uint32_t data = 0, first = 0;   // where the sound's data starts in the file; its first sample's number
  std::vector<Sample> samples;
  Bytes bytes;
};
struct Lang {
  bool ok = false;
  std::string folder;                    // "audio/us/"
  Bytes sem;
  std::vector<uint32_t> first, scripts;  // each bank's first script; each script's place in the sem
  Bank banks[kBanks];
};

std::mutex g_mutex;
Read g_read;
Lang g_lang[2];           // 0 English, 1 Japanese
int g_now = 0;            // the language the lists go by
std::map<int, std::string> g_names;   // the disc's
fs::path g_folder;
std::map<int, Mine> g_mine;
std::atomic<uint64_t> g_generation{1};
std::string g_song_path;  // the song last decoded, for a change of its start or volume
hps::Pcm g_song;

bool read_file(const std::string& path, Bytes& out) {
  out.clear();
  if (!g_read) return false;
  if (g_read(path, out) && !out.empty()) return true;
  const size_t slash = path.rfind('/');   // (a folder of the disc's files laid flat: tests)
  return slash != std::string::npos && path.compare(0, 9, "audio/us/") == 0 && g_read(path.substr(slash + 1), out) && !out.empty();
}

// ---- the scripts
bool open_lang(Lang& l, const std::string& folder) {
  l = Lang();
  l.folder = folder;
  if (!read_file(folder + "smash2.sem", l.sem)) return false;
  size_t at = 0;
  std::vector<uint32_t> lists[4];
  for (int k = 0; k < 4; ++k) {
    const uint32_t n = be32(l.sem, at);
    at += 4;
    if (n > 100000 || at + (size_t)n * 4 > l.sem.size()) return false;
    for (uint32_t i = 0; i < n; ++i) lists[k].push_back(be32(l.sem, at + (size_t)i * 4));
    at += (size_t)n * 4;
  }
  l.first = lists[2];
  l.scripts = lists[3];
  l.ok = l.first.size() == (size_t)kBanks && !l.scripts.empty();
  return l.ok;
}
// The sample a sound's script plays; -1: none.
int sample_of(const Lang& l, int id) {
  const int bank = id / 10000, k = id % 10000;
  if (!l.ok || id < 0 || bank >= kBanks) return -1;
  const size_t script = (size_t)l.first[bank] + (size_t)k;
  const size_t end = bank + 1 < kBanks ? l.first[bank + 1] : l.scripts.size();
  if (script >= end || script >= l.scripts.size()) return -1;
  const size_t stop = script + 1 < l.scripts.size() ? l.scripts[script + 1] : l.sem.size();
  for (size_t p = l.scripts[script]; p + 4 <= l.sem.size() && p < stop; p += 4) {
    const uint32_t w = be32(l.sem, p);
    if (w >> 24 == 1) return (int)(w & 0xFFFFFF);
    if (w >> 24 == 14) break;
  }
  return -1;
}
int sounds_in(const Lang& l, int bank) {
  if (!l.ok || bank < 0 || bank >= kBanks) return 0;
  return (int)((bank + 1 < kBanks ? l.first[bank + 1] : (uint32_t)l.scripts.size()) - l.first[bank]);
}

// ---- a bank
Bank& bank_of(Lang& l, int bank) {
  Bank& b = l.banks[bank];
  if (b.tried) return b;
  b.tried = true;
  b.path = l.folder + kBankFiles[bank] + ".ssm";
  if (!read_file(b.path, b.bytes) || b.bytes.size() < 0x10) return b;
  const uint32_t table = be32(b.bytes, 0), data_size = be32(b.bytes, 4), count = be32(b.bytes, 8);
  b.first = be32(b.bytes, 12);
  b.data = (table + 0x10 + 31) & ~31u;
  if (count > 4096 || (uint64_t)b.data + data_size > b.bytes.size() || (uint64_t)table + 0x10 > b.bytes.size()) return b;
  size_t at = 0x10;
  for (uint32_t i = 0; i < count; ++i) {
    Sample s;
    const uint32_t channels = be32(b.bytes, at);
    s.rate = be32(b.bytes, at + 4);
    at += 8;
    if (channels < 1 || channels > 2 || at + (size_t)channels * 0x40 > (size_t)table + 0x10) return b;
    for (uint32_t c = 0; c < channels; ++c, at += 0x40) {
      Channel ch;
      ch.entry = at;
      ch.loops = b.bytes[at] != 0 || b.bytes[at + 1] != 0;
      ch.end = be32(b.bytes, at + 8);
      ch.start = be32(b.bytes, at + 12);
      s.ch.push_back(ch);
    }
    b.samples.push_back(std::move(s));
  }
  b.ok = true;
  return b;
}
// How many samples a channel holds, and whether this can replace it: it starts a frame, ends in the file.
uint32_t samples_of(const Bank& b, const Channel& c) {
  if (c.start % 16 != 2 || c.end < c.start || c.end % 16 < 2) return 0;
  if ((uint64_t)b.data + (uint64_t)(c.end / 16 + 1) * 8 > b.bytes.size()) return 0;
  return (c.end / 16 - c.start / 16) * 14 + (c.end % 16 - 1);
}
// A channel as plain sound, from the bank's bytes as given (the disc's, or with a replacement laid over).
std::vector<float> decode(const Bank& b, const Bytes& bytes, const Channel& c) {
  std::vector<float> out;
  const uint32_t n = samples_of(b, c);
  if (!n) return out;
  int16_t coef[16];
  for (int k = 0; k < 16; ++k) coef[k] = be16s(bytes, c.entry + 16 + (size_t)k * 2);
  int h1 = be16s(bytes, c.entry + 52), h2 = be16s(bytes, c.entry + 54);
  out.reserve(n);
  for (size_t f = c.start / 16; out.size() < n; ++f) {
    const uint8_t* p = bytes.data() + b.data + f * 8;
    const int pair = (p[0] >> 4) & 7, scale = 1 << (p[0] & 15);
    for (int i = 0; i < 14 && out.size() < n; ++i) {
      int nib = i & 1 ? p[1 + i / 2] & 15 : p[1 + i / 2] >> 4;
      if (nib >= 8) nib -= 16;
      const long long v = ((long long)nib * scale * 2048 + 1024 + (long long)coef[pair * 2] * h1 + (long long)coef[pair * 2 + 1] * h2) >> 11;
      const int s = (int)std::clamp<long long>(v, -32768, 32767);
      h2 = h1; h1 = s;
      out.push_back((float)s);
    }
  }
  return out;
}

struct Where { int bank = -1, index = -1; };
// The sound's sample in its language's bank, the bank read.
Where where(Lang& l, int id) {
  Where w;
  const int sample = sample_of(l, id);
  if (sample < 0) return w;
  Bank& b = bank_of(l, id / 10000);
  if (!b.ok || sample < (int)b.first || sample >= (int)(b.first + b.samples.size())) return w;
  w.bank = id / 10000;
  w.index = sample - (int)b.first;
  return w;
}

// ---- the disc's names
void read_names() {
  g_names.clear();
  Bytes st;
  if (!read_file("SmSt.dat", st) || st.size() < 0x40) return;
  const uint32_t data_size = be32(st, 4), relocs = be32(st, 8), roots = be32(st, 12);
  const uint64_t root_at = 0x20ull + data_size + (uint64_t)relocs * 4;
  if (!roots || root_at + 8 > st.size()) return;
  const auto at = [&](uint32_t off) { return (size_t)0x20 + off; };   // (offsets are from the data's start)
  const uint32_t root = be32(st, (size_t)root_at);
  const uint32_t names = be32(st, at(root) + 12), count = be32(st, at(root) + 16), ids = be32(st, at(root) + 20);
  if (count > 20000 || at(names) + (uint64_t)count * 4 > st.size() || at(ids) + (uint64_t)count * 4 > st.size()) return;
  for (uint32_t i = 0; i < count; ++i) {
    const size_t p = at(be32(st, at(names) + (size_t)i * 4));
    std::string s;
    for (size_t k = p; k < st.size() && st[k] && s.size() < 48; ++k) s.push_back((char)st[k]);
    g_names[(int)be32(st, at(ids) + (size_t)i * 4)] = s;
  }
}

// ---- the groups
std::vector<int> ids_of(const Lang& l, int group) {
  std::vector<int> ids;
  if (group == kMenus) { ids.assign(std::begin(kMenuSounds), std::end(kMenuSounds)); return ids; }
  std::vector<int> banks;
  if (group == kAnnouncer) banks.assign(std::begin(kAnnouncerBanks), std::end(kAnnouncerBanks));
  else if (group >= 0 && group < 26 && kFighterBank[group] >= 0) banks.push_back(kFighterBank[group]);
  for (int b : banks) for (int k = 0; k < sounds_in(l, b); ++k) ids.push_back(b * 10000 + k);
  return ids;
}
int group_of(int id) {
  for (int m : kMenuSounds) if (m == id) return kMenus;
  const int bank = id / 10000;
  for (int b : kAnnouncerBanks) if (b == bank) return kAnnouncer;
  for (int f = 0; f < 26; ++f) if (kFighterBank[f] == bank) return f;
  return -1;
}

Info info_locked(int id) {
  Info out;
  out.id = id;
  Lang& l = g_lang[g_now];
  const auto n = g_names.find(id);
  out.name = n != g_names.end() ? n->second : std::string();
  out.label = label_of(id, out.name);
  const Where w = where(l, id);
  if (w.bank < 0) return out;
  const Bank& b = l.banks[w.bank];
  const Sample& s = b.samples[(size_t)w.index];
  out.rate = s.rate;
  out.channels = (int)s.ch.size();
  out.samples = samples_of(b, s.ch[0]);
  for (const Channel& c : s.ch) { out.loops = out.loops || c.loops; if (samples_of(b, c) != out.samples) out.samples = 0; }
  out.mine = g_mine.count(id) != 0;
  return out;
}

// ---- making one
std::string cache_path(int lang, int id) { return (g_folder / "sfx" / ((lang ? "j" : "u") + std::to_string(id) + ".sfx")).u8string(); }

void put32(Bytes& v, uint32_t x) { for (int k = 0; k < 4; ++k) v.push_back((uint8_t)(x >> (24 - 8 * k))); }
bool save_overlay(const std::string& path, const Overlay& o) {
  Bytes v = {'S', 'F', 'X', '1'};
  put32(v, (uint32_t)o.path.size());
  v.insert(v.end(), o.path.begin(), o.path.end());
  put32(v, o.file_size);
  for (const std::vector<Piece>* list : {&o.checks, &o.pieces}) {
    put32(v, (uint32_t)list->size());
    for (const Piece& p : *list) { put32(v, p.at); put32(v, (uint32_t)p.bytes.size()); v.insert(v.end(), p.bytes.begin(), p.bytes.end()); }
  }
  std::error_code ec;
  fs::create_directories(fs::u8path(path).parent_path(), ec);
  std::ofstream f(fs::u8path(path), std::ios::binary | std::ios::trunc);
  f.write((const char*)v.data(), (std::streamsize)v.size());
  f.flush();
  return (bool)f;
}
bool load_overlay(const std::string& path, Overlay& o) {
  o = Overlay();
  std::error_code ec;
  const uint64_t size = fs::file_size(fs::u8path(path), ec);
  if (ec || size < 16 || size > (8u << 20)) return false;
  Bytes v((size_t)size);
  std::ifstream f(fs::u8path(path), std::ios::binary);
  f.read((char*)v.data(), (std::streamsize)size);
  if ((uint64_t)f.gcount() != size || std::memcmp(v.data(), "SFX1", 4) != 0) return false;
  size_t at = 4;
  const auto take = [&](uint32_t& x) { if (at + 4 > v.size()) return false; x = be32(v, at); at += 4; return true; };
  uint32_t n = 0;
  if (!take(n) || n > 64 || at + n > v.size()) return false;
  o.path.assign((const char*)v.data() + at, n);
  at += n;
  if (!take(o.file_size)) return false;
  for (std::vector<Piece>* list : {&o.checks, &o.pieces}) {
    uint32_t count = 0;
    if (!take(count) || count > 8) return false;
    for (uint32_t i = 0; i < count; ++i) {
      Piece p;
      uint32_t bytes = 0;
      if (!take(p.at) || !take(bytes) || at + bytes > v.size() || (uint64_t)p.at + bytes > o.file_size) return false;
      p.bytes.assign(v.begin() + (ptrdiff_t)at, v.begin() + (ptrdiff_t)(at + bytes));
      at += bytes;
      list->push_back(std::move(p));
    }
  }
  return !o.pieces.empty();
}

// The replacement for one language's sample: its pieces. False with the reason.
bool make(Lang& l, const Mine& m, const hps::Pcm& song, Overlay& o, std::string* why) {
  const auto fail = [&](const char* text) { if (why) *why = text; return false; };
  const Where w = where(l, m.id);
  if (w.bank < 0) return fail("The game's sound could not be read from the disc.");
  const Bank& b = l.banks[w.bank];
  const Sample& s = b.samples[(size_t)w.index];
  o = Overlay();
  o.path = b.path;
  o.file_size = (uint32_t)b.bytes.size();
  const size_t from = (size_t)m.start * (song.rate / 10);
  if (from >= song.size()) return fail("The song is shorter than where the sound starts.");
  const double gain = std::pow(10.0, std::clamp(m.volume, kVolumeLow, kVolumeHigh) / 20.0);
  for (size_t c = 0; c < s.ch.size(); ++c) {
    const Channel& ch = s.ch[c];
    const uint32_t n = samples_of(b, ch);
    if (ch.loops) return fail("This sound loops in the game. A looping sound cannot be replaced yet.");
    if (!n || s.rate < 4000 || s.rate > 48000) return fail("This sound is kept in a way that cannot be replaced.");
    // The song from its start mark: as much as the sound lasts, one channel (both mixed) or its own side.
    const size_t want = std::min<size_t>(song.size() - from, (size_t)((double)n * song.rate / s.rate) + 64);
    std::vector<float> in(want);
    for (size_t i = 0; i < want; ++i)
      in[i] = s.ch.size() == 1 ? ((float)song.left[from + i] + (float)song.right[from + i]) * 0.5f : (float)(c ? song.right : song.left)[from + i];
    std::vector<float> at_rate = resample(in, song.rate, s.rate);
    at_rate.resize(n, 0.0f);
    // No click where it is cut: 3 ms in at the start, 8 ms out at the end of what is heard.
    const size_t heard = std::min<size_t>(n, (size_t)((double)want * s.rate / song.rate));
    const size_t in_n = std::min<size_t>(heard, s.rate * 3 / 1000), out_n = std::min<size_t>(heard, s.rate * 8 / 1000);
    for (size_t i = 0; i < in_n; ++i) at_rate[i] *= (float)i / (float)in_n;
    for (size_t i = 0; i < out_n; ++i) at_rate[heard - 1 - i] *= (float)i / (float)out_n;
    std::vector<int16_t> pcm(n);
    for (size_t i = 0; i < n; ++i) pcm[i] = (int16_t)std::lround(std::clamp((double)at_rate[i] * gain, -32768.0, 32767.0));
    int16_t coef[16];
    Bytes frames;
    hps::encode_mono(pcm, coef, frames);
    const size_t f0 = ch.start / 16, f1 = ch.end / 16;
    if (frames.size() != (f1 - f0 + 1) * 8) return fail("The sound could not be packed.");
    // Where the sample is, as a check that the file on the disc is this one.
    o.checks.push_back({(uint32_t)ch.entry + 8, Bytes(b.bytes.begin() + (ptrdiff_t)ch.entry + 8, b.bytes.begin() + (ptrdiff_t)ch.entry + 16)});
    Piece head;   // the coefficients, the gain, the first frame's header, the history (silence)
    head.at = (uint32_t)ch.entry + 16;
    for (int k = 0; k < 16; ++k) { head.bytes.push_back((uint8_t)((uint16_t)coef[k] >> 8)); head.bytes.push_back((uint8_t)coef[k]); }
    head.bytes.insert(head.bytes.end(), {0, 0, 0, frames[0], 0, 0, 0, 0});
    o.pieces.push_back(std::move(head));
    o.pieces.push_back({b.data + (uint32_t)f0 * 8, std::move(frames)});
  }
  return true;
}

bool save_locked() {
  nlohmann::json j = nlohmann::json::object();
  for (const auto& m : g_mine) j[std::to_string(m.first)] = {{"song", m.second.song}, {"name", m.second.song_name}, {"start", m.second.start}, {"volume", m.second.volume}};
  std::error_code ec;
  fs::create_directories(g_folder, ec);
  const fs::path tmp = g_folder / "sfx.json.new";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << j.dump(1, ' ', false, nlohmann::json::error_handler_t::replace);
    f.flush();
    if (!f) return false;
  }
  fs::rename(tmp, g_folder / "sfx.json", ec);
  return !ec;
}

std::shared_ptr<const std::vector<float>> hear(int id, bool own) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Lang& l = g_lang[g_now];
  const Where w = where(l, id);
  if (w.bank < 0) return nullptr;
  const Bank& b = l.banks[w.bank];
  const Sample& s = b.samples[(size_t)w.index];
  Bytes over;
  if (own) {
    Overlay o;
    if (!load_overlay(cache_path(g_now, id), o) || o.file_size != b.bytes.size()) return nullptr;
    over = b.bytes;
    for (const Piece& p : o.pieces) std::copy(p.bytes.begin(), p.bytes.end(), over.begin() + p.at);
  }
  std::vector<float> side[2];
  for (size_t c = 0; c < s.ch.size() && c < 2; ++c) side[c] = resample(decode(b, own ? over : b.bytes, s.ch[c]), s.rate, 32000);
  if (side[0].empty()) return nullptr;
  if (s.ch.size() < 2) side[1] = side[0];
  auto out = std::make_shared<std::vector<float>>();
  const size_t n = std::min(side[0].size(), side[1].size());
  out->reserve(n * 2);
  for (size_t i = 0; i < n; ++i) { out->push_back(side[0][i]); out->push_back(side[1][i]); }
  return out;
}
}  // namespace

std::vector<float> resample(const std::vector<float>& in, uint32_t from, uint32_t to) {
  if (from == to || in.empty() || !from || !to) return in;
  // A windowed sinc, cut at the lower of the two rates.
  const double step = (double)from / to, cut = std::min(1.0, (double)to / from);
  const int half = (int)std::ceil(12.0 / cut);
  std::vector<float> out((size_t)((double)in.size() * to / from));
  for (size_t i = 0; i < out.size(); ++i) {
    const double centre = (double)i * step;
    const long long c = (long long)std::floor(centre);
    double sum = 0, weight = 0;
    for (long long k = c - half + 1; k <= c + half; ++k) {
      if (k < 0 || k >= (long long)in.size()) continue;
      const double x = ((double)k - centre) * cut, u = ((double)k - centre) / half;
      const double sinc = std::fabs(x) < 1e-9 ? 1.0 : std::sin(3.14159265358979 * x) / (3.14159265358979 * x);
      const double w = sinc * (0.5 + 0.5 * std::cos(3.14159265358979 * u));
      sum += w * in[(size_t)k];
      weight += w;
    }
    out[i] = (float)(std::fabs(weight) > 1e-9 ? sum / weight : 0.0);
  }
  return out;
}

std::string label_of(int id, const std::string& disc_name) {
  static const struct { int id; const char* label; } kOwn[] = {
      {174, "Move"}, {173, "Select"}, {172, "Back"}, {175, "Error"}, {177, "Pause"}, {193, "Snapshot"}, {183, "Hand: put down"},
      {184, "Hand: push"}, {185, "Door opens"}, {186, "Door closes"},
      {510000, "Captain Falcon"}, {510001, "Donkey Kong"}, {510002, "Dr. Mario"}, {510003, "Fighting Wire Frames"}, {510008, "Giga Koopa (JP)"},
      {510009, "Giga Bowser"}, {510010, "Mr. Game & Watch"}, {510011, "Ice Climbers"}, {510012, "Roy"}, {510013, "Purin (JP)"},
      {510016, "Koopa (JP)"}, {510017, "Bowser"}, {510019, "Young Link"}, {510025, "Master Hand"}, {510032, "Sheik"},
      {510034, "Defeated"}, {510035, "Five"}, {510036, "Four"}, {510037, "GAME! (a match ends)"}, {510038, "Game"}, {510039, "GO!"},
      {510040, "One"}, {510041, "Player 1"}, {510042, "Player 2"}, {510043, "Player 3"}, {510044, "Player 4"}, {510045, "Ready"},
      {510046, "Success!"}, {510047, "Three"}, {510048, "Time up"}, {510049, "Time!"}, {510050, "Two"}, {510051, "Team"},
      {510052, "Break the Targets"}, {510053, "Computer player"},
      {50000, "No Contest"}, {50001, "Sudden Death"}, {50002, "Blue team"}, {50003, "Green team"}, {50004, "Red team"},
      {50005, "This game's winner is"}, {50006, "Wins"}, {30004, "Choose your character"}, {40000, "A new record"},
      {40001, "Congratulations"}, {40002, "Continue?"}, {40003, "Game Over"}, {40008, "Failure"},
  };
  for (const auto& o : kOwn) if (o.id == id) return o.label;
  // The disc's own name, tidied: "SFXv_fox_comeon" -> "Comeon", with the words we know put in English.
  std::string s = disc_name;
  if (s.empty()) return "Sound " + std::to_string(id);
  const bool voice = s.compare(0, 5, "SFXv_") == 0;
  for (const char* lead : {"SFXnr_", "SFXv_", "SFX_se_", "SFX_cs_", "SFX_", "SFX"}) if (s.compare(0, std::strlen(lead), lead) == 0) { s.erase(0, std::strlen(lead)); break; }
  while (!s.empty() && s[0] == '_') s.erase(0, 1);
  // Past the fighter's own name ("fox_", "foxB_").
  const size_t under = s.find('_');
  if (id >= 60000 && id < 320000 && under != std::string::npos && under + 1 < s.size()) s.erase(0, under + 1);
  static const struct { const char* word; const char* english; } kWords[] = {
      {"atk", "Attack "}, {"huttobi", "Sent flying "}, {"yarare", "Hurt "}, {"hosikie", "Star KO"}, {"nemuru", "Sleeping"},
      {"gake", "Ledge"}, {"hura", "Dizzy"}, {"motiage", "Lifting"}, {"otto", "Teetering"}, {"rakka", "Falling "},
      {"kakatte", "Taunt"}, {"comeon", "Come on!"}, {"jump", "Jump"}, {"appeal", "Taunt "}, {"win", "Win "}, {"damage", "Hurt "},
  };
  for (const auto& w : kWords) {
    const size_t n = std::strlen(w.word);
    if (s.compare(0, n, w.word) == 0 && (s.size() == n || (s[n] >= '0' && s[n] <= '9'))) { s = std::string(w.english) + s.substr(n); break; }
  }
  for (char& c : s) if (c == '_') c = ' ';
  while (!s.empty() && s.back() == ' ') s.pop_back();
  if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32);
  if (s.empty()) s = "Sound " + std::to_string(id);
  return voice || id < 60000 || id >= 320000 ? s : s + " (move)";
}

bool open_disc(Read read, bool english) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_read = std::move(read);
  open_lang(g_lang[0], "audio/us/");
  open_lang(g_lang[1], "audio/");
  g_now = english && g_lang[0].ok ? 0 : g_lang[1].ok ? 1 : 0;
  read_names();
  ++g_generation;
  return g_lang[g_now].ok;
}
bool ready() { std::lock_guard<std::mutex> lock(g_mutex); return g_lang[g_now].ok; }

std::vector<Info> group(int group) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Info> out;
  Lang& l = g_lang[g_now];
  std::map<int, size_t> by_sample;
  for (int id : ids_of(l, group)) {
    const int sample = sample_of(l, id);
    if (sample < 0) continue;
    const auto have = by_sample.find(sample);
    if (have != by_sample.end()) { ++out[have->second].also; continue; }
    Info i = info_locked(id);
    if (!i.channels) continue;
    by_sample[sample] = out.size();
    out.push_back(std::move(i));
  }
  return out;
}
bool info(int id, Info& out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  out = info_locked(id);
  return out.channels != 0;
}
std::shared_ptr<const std::vector<float>> hear_game(int id) { return hear(id, false); }
std::shared_ptr<const std::vector<float>> hear_mine(int id) { return hear(id, true); }

void open(const std::string& folder) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = fs::u8path(folder);
  g_mine.clear();
  std::error_code ec;
  if (fs::file_size(g_folder / "sfx.json", ec) < (1u << 20) && !ec) {
    std::ifstream f(g_folder / "sfx.json", std::ios::binary);
    const nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
    if (j.is_object())
      for (auto it = j.begin(); it != j.end() && g_mine.size() < 2000; ++it) {
        if (!it.value().is_object()) continue;
        Mine m;
        m.id = std::atoi(it.key().c_str());
        if (m.id < 0 || m.id >= kBanks * 10000 || std::to_string(m.id) != it.key()) continue;
        const auto& v = it.value();
        if (v.count("song") && v["song"].is_string()) m.song = v["song"].get<std::string>();
        if (v.count("name") && v["name"].is_string()) m.song_name = v["name"].get<std::string>().substr(0, 64);
        if (v.count("start") && v["start"].is_number_integer()) m.start = (int)std::clamp<long long>(v["start"].get<long long>(), 0, kStartMost);
        if (v.count("volume") && v["volume"].is_number_integer()) m.volume = (int)std::clamp<long long>(v["volume"].get<long long>(), kVolumeLow, kVolumeHigh);
        g_mine[m.id] = std::move(m);
      }
  }
  ++g_generation;
}
bool mine(int id, Mine& out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_mine.find(id);
  if (it == g_mine.end()) return false;
  out = it->second;
  return true;
}
size_t count(int group) {
  std::lock_guard<std::mutex> lock(g_mutex);
  size_t n = 0;
  for (const auto& m : g_mine) n += group_of(m.first) == group;
  return n;
}

bool set(const Mine& in, const std::string& hps_path, std::string* why) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto fail = [&](const char* text) { if (why) *why = text; return false; };
  if (g_folder.empty()) return fail("Nothing is open.");
  Mine m = in;
  m.start = std::clamp(m.start, 0, kStartMost);
  m.volume = std::clamp(m.volume, kVolumeLow, kVolumeHigh);
  if (g_song_path != hps_path || g_song.size() == 0) {
    g_song_path.clear();
    std::error_code ec;
    const uint64_t size = fs::file_size(fs::u8path(hps_path), ec);
    if (ec || size == 0 || size > hps::kMaxBytes) return fail("The song could not be read: play it once in My songs.");
    Bytes file((size_t)size);
    std::ifstream f(fs::u8path(hps_path), std::ios::binary);
    f.read((char*)file.data(), (std::streamsize)size);
    hps::File song;
    if ((uint64_t)f.gcount() != size || !hps::parse(file.data(), file.size(), song)) return fail("The song could not be read: play it once in My songs.");
    g_song = hps::decode(song);
    if (g_song.size() == 0 || g_song.rate < 8000) return fail("The song has no sound in it.");
    g_song_path = hps_path;
  }
  // For every language the disc has: the same sound is another sample there.
  int made = 0;
  std::string reason;
  for (int lang = 0; lang < 2; ++lang) {
    if (!g_lang[lang].ok) continue;
    Overlay o;
    if (!make(g_lang[lang], m, g_song, o, &reason)) { if (lang == g_now) { if (why) *why = reason; return false; } continue; }
    if (!save_overlay(cache_path(lang, m.id), o)) return fail("It could not be saved: is the disk full?");
    ++made;
  }
  if (!made) { if (why) *why = reason.empty() ? "The game's sound could not be read from the disc." : reason; return false; }
  g_mine[m.id] = m;
  ++g_generation;
  if (!save_locked()) return fail("It could not be saved: is the disk full?");
  return true;
}
bool remove(int id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_mine.erase(id)) return false;
  std::error_code ec;
  for (int lang = 0; lang < 2; ++lang) fs::remove(fs::u8path(cache_path(lang, id)), ec);
  ++g_generation;
  return save_locked();
}
uint64_t generation() { return g_generation.load(); }

std::vector<Overlay> overlays() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Overlay> out;
  for (const auto& m : g_mine)
    for (int lang = 0; lang < 2; ++lang) {
      Overlay o;
      if (load_overlay(cache_path(lang, m.first), o)) out.push_back(std::move(o));
    }
  return out;
}

}  // namespace cosmetics_audio::sfx
