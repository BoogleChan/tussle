// Slippi Online networking (see slippi_net.h). Wire-compatible port of Dolphin's
// SlippiNetplayClient, SlippiMatchmaking and the user record.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "test_env.h"
#include "slippi_net.h"
#include "lobby_net.h"
#include "slippi_netplay_receive.h"
#include "slippi_online.h"
#include "slippi_report.h"
#include "slippi_account.h"
#include "slippi_input_suggestions.h"
#include "early_input.h"
#include "slippi_mm_ws.h"
#include "host.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <enet/enet.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "slippi_version.h"

using json = nlohmann::json;

namespace slippi {

const char* const SLIPPI_SEMVER = "3.7.0";

// Type-checked reads of JSON that came from a server or a file: a missing key, a null or a value of
// another type gives the default. None of these throws (value() and get<T>() do on a wrong type).
static const json* json_member(const json& j, const char* key) {
  if (!j.is_object()) return nullptr;
  auto it = j.find(key);
  return it == j.end() ? nullptr : &*it;
}
static std::string str_or(const json& j, const char* key, const char* def) {
  const json* v = json_member(j, key);
  return v && v->is_string() ? v->get<std::string>() : std::string(def);
}
static int int_or(const json& j, const char* key, int def) {
  const json* v = json_member(j, key);
  return v && v->is_number() ? v->get<int>() : def;
}
static uint32_t uint_or(const json& j, const char* key, uint32_t def) {
  const json* v = json_member(j, key);
  return v && v->is_number() ? v->get<uint32_t>() : def;
}
static bool bool_or(const json& j, const char* key, bool def) {
  const json* v = json_member(j, key);
  return v && v->is_boolean() ? v->get<bool>() : def;
}

uint64_t time_us() { return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
uint64_t time_ms() { return time_us() / 1000; }

// Test only. MELEE_NET_LOSS_PCT=P (1 to 99) drops P percent of the datagrams a game's netplay link
// receives, before ENet sees them, as a lossy connection does (ENet resends what was sent reliably;
// inputs carry their recent history). With MELEE_NET_LAG_MS / MELEE_NET_JITTER_MS it gives the test
// links of one PC a real connection's lag, jitter and loss. Unset, as it always is for a player
// (host::test_env), nothing changes.
static uint32_t test_loss_pct() {
  static const uint32_t pct = [] {
    const char* s = host::test_env::getenv("MELEE_NET_LOSS_PCT");
    const long v = s ? std::atol(s) : 0;
    return v > 0 && v < 100 ? (uint32_t)v : 0u;
  }();
  return pct;
}
static int ENET_CALLBACK test_loss_intercept(ENetHost*, ENetEvent*) {
  static thread_local uint64_t state = 0x2545F4914F6CDD1Dull ^ (uint64_t)time_us();
  state ^= state << 13; state ^= state >> 7; state ^= state << 17;
  return (state % 100) < test_loss_pct() ? 1 : 0;   // 1: taken (dropped); 0: ENet reads it
}

// ---------------------------------------------------------------- strings
static std::wstring utf8_to_wide(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}
static std::string wide_to_cp(const std::wstring& w, UINT cp) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(cp, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0);
  WideCharToMultiByte(cp, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
  return s;
}
std::string utf8_to_shiftjis(const std::string& s) { return wide_to_cp(utf8_to_wide(s), 932); }
std::string shiftjis_to_utf8(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(932, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, 0);
  MultiByteToWideChar(932, 0, s.data(), (int)s.size(), &w[0], n);
  return wide_to_cp(w, CP_UTF8);
}
std::string truncate_length_char(const std::string& input, int length) {
  // Count code points, not bytes (UTF8ToUTF32 / resize / UTF32toUTF8 in Dolphin).
  std::string out;
  int count = 0;
  for (size_t i = 0; i < input.size() && count < length; ) {
    unsigned char c = (unsigned char)input[i];
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    out.append(input, i, len);
    i += len; ++count;
  }
  return out;
}
static void convert_narrow_special_shiftjis(std::string& input) {
  static const std::unordered_map<char, uint16_t> table = {
      {'!', 0x8149}, {'"', 0x8168}, {'#', 0x8194}, {'$', 0x8190}, {'%', 0x8193}, {'&', 0x8195}, {'\'', 0x8166}, {'(', 0x8169},
      {')', 0x816a}, {'*', 0x8196}, {'+', 0x817b}, {',', 0x8143}, {'-', 0x817c}, {'.', 0x8144}, {'/', 0x815e}, {':', 0x8146},
      {';', 0x8147}, {'<', 0x8183}, {'=', 0x8181}, {'>', 0x8184}, {'?', 0x8148}, {'@', 0x8197}, {'[', 0x816d}, {'\\', 0x815f},
      {']', 0x816e}, {'^', 0x814f}, {'_', 0x8151}, {'`', 0x814d}, {'{', 0x816f}, {'|', 0x8162}, {'}', 0x8170}, {'~', 0x8160},
  };
  size_t pos = 0;
  while (pos < input.size()) {
    char c = input[pos];
    if ((unsigned char)c & 0x80) { pos += 2; continue; }
    auto it = table.find(c);
    if (it == table.end()) { ++pos; continue; }
    input.erase(pos, 1);
    // Dolphin inserts the little-endian bytes of the char16 in reverse, which yields big-endian order.
    input.insert(input.begin() + pos, (char)(it->second & 0xFF));
    input.insert(input.begin() + pos, (char)(it->second >> 8));
    pos += 2;
  }
}
std::string convert_string_for_game(const std::string& input, int length) {
  std::string sj = utf8_to_shiftjis(truncate_length_char(input, length));
  convert_narrow_special_shiftjis(sj);
  sj.resize(length * 2 + 1);
  return sj;
}
std::string convert_connect_code_for_game(const std::string& input) {
  std::string code;
  for (char c : input) { if (c == '#') { code += (char)0x81; code += (char)0x94; } else code += c; }
  code.resize(8 + 2);
  return code;
}

// ---------------------------------------------------------------- ENet
static bool g_enet_ready = false;
bool enet_ready() {
  if (!g_enet_ready) { if (enet_initialize() < 0) { host::log("slippi: enet_initialize failed"); return false; } g_enet_ready = true; }
  return true;
}
static void wakeup_thread(ENetHost* host) {
  if (!host) return;
  ENetAddress address;
  if (host->address.port != 0) address.port = host->address.port;
  else enet_socket_get_address(host->socket, &address);
  address.host = 0x0100007f;
  uint8_t byte = 0;
  ENetBuffer buf; buf.data = &byte; buf.dataLength = 1;
  enet_socket_send(host->socket, &address, &buf, 1);
}
static int ENET_CALLBACK intercept_callback(ENetHost* host, ENetEvent* event) {
  if (test_loss_pct() > 0 && test_loss_intercept(host, event)) return 1;   // tests: stays lossy once connected
  if (host->receivedDataLength == 1 && host->receivedData[0] == 0) { event->type = (ENetEventType)42; return 1; }
  return 0;
}
static std::string peer_key(ENetPeer* p) { std::stringstream s; s << p->address.host << "-" << p->address.port; return s.str(); }

// By default ENet drops unreliable packets while the round trip time is rising, and pads and acks are
// all unreliable: a latency increase became gaps in the other player's inputs, which stall. This
// traffic is far too small for backing off to relieve anything. A deceleration of 0 keeps the throttle
// at full, and ENet sends the setting to the peer, so it stops throttling what it sends too (3.7.0).
static void disable_packet_throttle_drops(ENetPeer* peer) {
  enet_peer_throttle_configure(peer, ENET_PEER_PACKET_THROTTLE_INTERVAL, ENET_PEER_PACKET_THROTTLE_ACCELERATION, 0);
}

// Input suggestions from the adapter read thread go out through the live client. The pointer is set
// and cleared under this mutex, so that thread never uses a client that has started tearing down.
static std::mutex g_suggestion_sink_mutex;
static NetplayClient* g_suggestion_sink = nullptr;
static void send_suggestion_for_adapter_report(const uint64_t poll_counts[4], const uint8_t report[37]) {
  std::lock_guard<std::mutex> lk(g_suggestion_sink_mutex);
  if (!g_suggestion_sink) return;
  if (auto s = suggestions::on_adapter_report(poll_counts, report))
    g_suggestion_sink->SendSlippiPadSuggestion(s->target_frame, s->seq, s->pad.data());
}
// An adapter report as the pad the game would send for it (bindings, controller options, rest clamp).
// Without this the suggestions module had no way to read a report, and no suggestion was ever sent.
static std::optional<suggestions::Pad> adapter_report_pad(int adapter_port, const uint8_t report[suggestions::ADAPTER_REPORT_SIZE]) {
  suggestions::Pad pad{};
  if (!host::input_suggestion_pad(adapter_port, report, pad.data())) return std::nullopt;
  return pad;
}

// ---------------------------------------------------------------- suggestion sampler
// MU 1.0.95's early-input sampler (host/early_input.cpp), cut down to what Slippi's own input
// suggestions need: the controllers are read about a thousand times a second between the game's
// polls, and a change that matters goes out as a suggestion at once. Only for a controller that is
// not on the GameCube adapter, whose reports already arrive this way.
static std::mutex g_sampler_mutex;
static std::thread g_sampler;
static std::atomic<bool> g_sampler_run{false};
static void sampler_loop() {
  uint64_t samples = 0, sent = 0;
  while (g_sampler_run.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const int port = suggestions::sample_port();
    if (port < 0 || port > 3) continue;
    const uint64_t polls = host::input_game_polls();   // before the read: a poll after it is a newer frame's
    host::PadState pads[4];
    host::input_read_devices(pads);
    ++samples;
    const host::PadState& p = pads[port];
    if (p.err != 0) continue;
    int8_t sx = p.stick_x, sy = p.stick_y, cx = p.sub_x, cy = p.sub_y;
    suggestions::rest_clamp(sx, sy);
    suggestions::rest_clamp(cx, cy);
    const suggestions::Pad pad = {(uint8_t)(p.button >> 8), (uint8_t)p.button, (uint8_t)sx, (uint8_t)sy, (uint8_t)cx, (uint8_t)cy, p.trig_l, p.trig_r};
    std::lock_guard<std::mutex> lk(g_suggestion_sink_mutex);
    if (!g_suggestion_sink) continue;
    if (auto s = suggestions::on_sampled_pad(polls, pad)) {
      g_suggestion_sink->SendSlippiPadSuggestion(s->target_frame, s->seq, s->pad.data());
      ++sent;
    }
  }
  host::log("slippi: suggestion sampler: %llu reads, %llu suggestions sent", (unsigned long long)samples, (unsigned long long)sent);
}
void start_suggestion_sampler() {
  std::lock_guard<std::mutex> lk(g_sampler_mutex);
  if (g_sampler_run.load(std::memory_order_acquire)) return;
  if (g_sampler.joinable()) g_sampler.join();
  g_sampler_run.store(true, std::memory_order_release);
  g_sampler = std::thread(sampler_loop);
}
void stop_suggestion_sampler() {
  std::lock_guard<std::mutex> lk(g_sampler_mutex);
  g_sampler_run.store(false, std::memory_order_release);
  if (g_sampler.joinable()) g_sampler.join();
}

// ---------------------------------------------------------------- Packet
void Packet::append(const void* data, size_t size) { const uint8_t* p = (const uint8_t*)data; buf_.insert(buf_.end(), p, p + size); }
Packet& Packet::operator<<(uint8_t v) { buf_.push_back(v); return *this; }
Packet& Packet::operator<<(uint16_t v) { buf_.push_back((uint8_t)(v >> 8)); buf_.push_back((uint8_t)v); return *this; }
Packet& Packet::operator<<(uint32_t v) { for (int i = 3; i >= 0; --i) buf_.push_back((uint8_t)(v >> (8 * i))); return *this; }
Packet& Packet::operator<<(const std::string& s) { *this << (uint32_t)s.size(); append(s.data(), s.size()); return *this; }
bool Packet::check(size_t n) { if (!ok_ || pos_ + n > buf_.size()) { ok_ = false; return false; } return true; }
Packet& Packet::operator>>(uint8_t& v) { if (check(1)) v = buf_[pos_++]; return *this; }
Packet& Packet::operator>>(bool& v) { uint8_t b = 0; *this >> b; v = b != 0; return *this; }
Packet& Packet::operator>>(uint16_t& v) { if (check(2)) { v = (uint16_t)((buf_[pos_] << 8) | buf_[pos_ + 1]); pos_ += 2; } return *this; }
Packet& Packet::operator>>(uint32_t& v) {
  if (check(4)) { v = ((uint32_t)buf_[pos_] << 24) | ((uint32_t)buf_[pos_ + 1] << 16) | ((uint32_t)buf_[pos_ + 2] << 8) | buf_[pos_ + 3]; pos_ += 4; }
  return *this;
}
Packet& Packet::operator>>(int32_t& v) { uint32_t u = 0; *this >> u; v = (int32_t)u; return *this; }
Packet& Packet::operator>>(std::string& s) {
  uint32_t n = 0; *this >> n;
  if (check(n)) { s.assign((const char*)&buf_[pos_], n); pos_ += n; }
  return *this;
}

// Tests only (MELEE_TEST_MM_HOST=<ip>:<port>): the matchmaking stand-in (port/tests/mm_standin.cpp)
// answers in place of mm.slippi.gg, and while it is set no other Slippi server is asked either (the
// profile refresh and the version check), so test identities never reach Slippi.
static bool mm_test_server(std::string* host, int* port) {
  static const std::string spec = [] { const char* v = host::test_env::getenv("MELEE_TEST_MM_HOST"); return std::string(v ? v : ""); }();
  const size_t colon = spec.rfind(':');
  if (spec.empty() || colon == std::string::npos) return false;
  if (host) *host = spec.substr(0, colon);
  if (port) *port = std::atoi(spec.c_str() + colon + 1);
  return true;
}

// ---------------------------------------------------------------- user
static std::filesystem::path logged_out_file(const std::string& dir) { return std::filesystem::path(dir) / "logged-out"; }
User::User(std::string user_dir) : dir_(std::move(user_dir)) {
  std::error_code ec;
  stay_out_ = std::filesystem::exists(logged_out_file(dir_), ec);
  if (AttemptLogin()) RefreshFromServer();
}
void User::StayOut(bool out) {
  if (stay_out_ == out) return;
  stay_out_ = out;
  std::error_code ec;
  if (out) {
    std::filesystem::create_directories(dir_, ec);
    std::ofstream(logged_out_file(dir_), std::ios::trunc) << "Logged out of Slippi in this game. Log in there, or delete this file.\n";
  } else {
    std::filesystem::remove(logged_out_file(dir_), ec);
  }
}
account::Profile User::Find(const std::string& user_dir) { return account::resolve(user_dir); }
bool User::Adopt(const account::Profile& found) {
  account_file_ = found ? found.file.string() : std::string();
  account_discovered_ = true;
  if (found) StayOut(false);
  return Take(found);
}
void User::RefreshFromServer() {
  if (refresh_.valid() && refresh_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  UserInfo me = GetUserInfo();
  if (me.uid.empty()) return;
  if (Matchmaking::local_peer.enabled) return;   // local test peering stays off Slippi's servers
  if (mm_test_server(nullptr, nullptr)) return;  // so does the matchmaking stand-in
  std::shared_ptr<std::atomic<bool>> alive = alive_;
  refresh_ = std::async(std::launch::async, [this, me, alive] {
    // Nothing may leave this thread as an exception: that would end the process.
    try {
      std::string response; int status = 0;
      if (!report::http_get("https://users-rest-dot-slippi.uc.r.appspot.com/user/" + me.uid, &response, &status) || status != 200) {
        host::log("slippi: profile refresh unavailable (HTTP %d); keeping user.json", status);
        return;
      }
      json j = json::parse(response, nullptr, false);
      if (j.is_discarded() || !alive->load()) return;
      if (!j.is_object()) { host::log("slippi: profile refresh: unexpected response; keeping user.json"); return; }
      const std::string name = str_or(j, "displayName", ""), code = str_or(j, "connectCode", "");
      const std::string latest = str_or(j, "latestVersion", "");
      // All sixteen must be text, or the stored messages stay.
      std::vector<std::string> chat;
      if (const json* cm = json_member(j, "chatMessages"))
        if (cm->is_array() && cm->size() == 16)
          for (const auto& m : *cm) if (m.is_string()) chat.push_back(m.get<std::string>());
      std::lock_guard<std::mutex> lock(mutex_);
      if (info_.uid != me.uid) return;
      if (!name.empty()) info_.display_name = name;
      if (!code.empty()) info_.connect_code = code;
      if (!latest.empty()) info_.latest_version = latest;
      if (chat.size() == 16) info_.chat_messages = std::move(chat);
      host::log("slippi: profile refreshed from server: %s (%s)", info_.display_name.c_str(), info_.connect_code.c_str());
      if (!latest.empty()) host::log("slippi: the servers are on version %s, this build speaks %s%s", latest.c_str(), SLIPPI_SEMVER,
                                     version_newer(latest, SLIPPI_SEMVER) ? ": online play is off until this build is updated" : "");
    } catch (const std::exception& e) {
      host::log("slippi: profile refresh failed (%s); keeping user.json", e.what());
    } catch (...) {
      host::log("slippi: profile refresh failed; keeping user.json");
    }
  });
}
bool User::CheckSessionCompatibilityAt(uint64_t generation, std::string* error, VersionFetch fetch) {
  // Matchmaking and the render thread's asynchronous poll can request the same check. Keep the
  // network request off the render thread and share its result instead of repeating HTTP at
  // queue entry, "connecting to player", and the first game's ready screen.
  std::lock_guard<std::mutex> lock(compatibility_request_mutex_);
  if (verified_generation_ != generation) {
    const uint64_t start = time_ms();
    verified_ok_ = CheckOnlineCompatibility(&verified_error_, fetch);
    verified_generation_ = generation;
    host::log("slippi: version verification %s in %llu ms", verified_ok_ ? "passed" : "refused",
              (unsigned long long)(time_ms() - start));
  }
  *error = verified_error_;
  return verified_ok_;
}
bool User::CheckSessionCompatibility(std::string* error, VersionFetch fetch) {
  return CheckSessionCompatibilityAt(compatibility_generation_.load(), error, fetch);
}
int User::PollOnlineCompatibility(std::string* error, VersionFetch fetch) {
  if (!compatibility_done_) {
    if (!compatibility_.valid()) {
      const uint64_t generation = compatibility_generation_.load();
      compatibility_ = std::async(std::launch::async, [this, fetch, generation] {
        std::string reason;
        const bool ok = CheckSessionCompatibilityAt(generation, &reason, fetch);
        return VersionResult{ok, std::move(reason), generation};
      });
    }
    if (compatibility_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
    auto result = compatibility_.get();
    if (result.generation != compatibility_generation_) return 0;  // cancelled/preceding game's request
    compatibility_ok_ = result.ok;
    compatibility_error_ = std::move(result.error);
    compatibility_done_ = true;
  }
  *error = compatibility_error_;
  return compatibility_ok_ ? 1 : -1;
}
bool User::CheckOnlineCompatibility(std::string* error, VersionFetch fetch) {
  *error = "Could not check Slippi version. Try again.";
  const UserInfo me = GetUserInfo();
  if (me.uid.empty()) { *error = "Sign in to Slippi before playing online."; return false; }
  if (mm_test_server(nullptr, nullptr)) { error->clear(); return true; }   // tests: the stand-in, no version server
  try {
    // Three tries, then the version the account last reported (user.json, which the Slippi
    // Launcher keeps current, or the profile refresh). One failed request used to block online
    // play outright for a player whose network or Windows refused this request. No known
    // version at all still blocks.
    // A server that failed all three tries once this session gets one try after that: every search
    // waited out three timeouts (up to a minute) before it could start.
    static std::atomic<bool> unreachable{false};
    std::string latest;
    int status = 0;
    const int tries = unreachable.load() ? 1 : 3;
    for (int attempt = 0; attempt < tries && latest.empty(); ++attempt) {
      if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(700));
      std::string response;
      status = 0;
      if (!(fetch ? fetch : report::http_get)("https://users-rest-dot-slippi.uc.r.appspot.com/user/" + me.uid, &response, &status) || status != 200)
        continue;
      const json reply = json::parse(response, nullptr, false);
      if (!reply.is_object()) continue;
      const std::string v = str_or(reply, "latestVersion", "");
      if (release_version_valid(v)) latest = v;
    }
    unreachable.store(latest.empty() && !fetch);   // tests pass their own transport: always three tries
    const std::filesystem::path cache = std::filesystem::u8path(dir_) / "version-check.json";
    if (latest.empty()) {
      // The last answer the server gave this game (kept below, three days at most) and the
      // account's own, whichever is newer.
      std::string known = me.latest_version;
      {
        std::ifstream in(cache, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const json saved = json::parse(text, nullptr, false);
        const std::string v = saved.is_object() ? str_or(saved, "latestVersion", "") : std::string();
        const json* checked = json_member(saved, "checkedAt");
        const int64_t at = checked && checked->is_number_integer() ? checked->get<int64_t>() : 0;
        const int64_t now = (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch()).count();
        if (release_version_valid(v) && now - at >= 0 && now - at < 3 * 24 * 3600 &&
            (!release_version_valid(known) || version_newer(v, known)))
          known = v;
      }
      if (!release_version_valid(known)) {
        host::log("slippi: the version check did not answer (HTTP %d) and the account has no known version", status);
        return false;
      }
      host::log("slippi: the version check did not answer (HTTP %d); going by the account's last known version %s", status,
                known.c_str());
      if (version_newer(known, SLIPPI_SEMVER)) {
        *error = "Slippi " + known + " is out. This build needs an update";
        return false;
      }
      error->clear();
      return true;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (info_.uid != me.uid) return false;  // the player signed out or changed accounts
      info_.latest_version = latest;
    }
    {
      std::error_code ec;
      std::filesystem::create_directories(cache.parent_path(), ec);
      std::ofstream out(cache, std::ios::trunc);
      out << json{{"latestVersion", latest},
                  {"checkedAt", (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
                                    std::chrono::system_clock::now().time_since_epoch()).count()}}.dump();
    }
    if (version_newer(latest, SLIPPI_SEMVER)) {
      *error = "Slippi " + latest + " is out. This build needs an update";
      return false;
    }
    error->clear();
    return true;
  } catch (...) {
    return false;
  }
}

bool User::AttemptLogin(bool rediscover) {
  if (rediscover) return Adopt(Find(dir_));
  if (stay_out_) return false;
  account::Profile profile;
  if (!account_discovered_) {
    profile = Find(dir_);
    account_file_ = profile ? profile.file.string() : std::string();
    account_discovered_ = true;
  } else if (!account_file_.empty()) {
    profile = account::read(account_file_);
  }
  return Take(profile);
}
bool User::Take(const account::Profile& profile) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::string previous_uid = info_.uid, previous_key = info_.play_key;
  if (profile) {
    const json& j = profile.data;
    info_.uid = str_or(j, "uid", "");
    info_.play_key = str_or(j, "playKey", "");
    info_.display_name = str_or(j, "displayName", "");
    info_.connect_code = str_or(j, "connectCode", "");
    info_.latest_version = str_or(j, "latestVersion", "");
    info_.chat_messages.clear();
    if (const json* cm = json_member(j, "chatMessages"))
      if (cm->is_array()) for (const auto& m : *cm) if (m.is_string()) info_.chat_messages.push_back(m.get<std::string>());
    if (info_.chat_messages.size() != 16) info_.chat_messages = GetDefaultChatMessages();
    bool was = logged_in_;
    logged_in_ = true;
    if (logged_in_ && !was) host::log("slippi: logged in as %s (%s)", info_.display_name.c_str(), info_.connect_code.c_str());
  } else {
    info_ = UserInfo();
    logged_in_ = false;
  }
  if (info_.uid != previous_uid || info_.play_key != previous_key) ResetOnlineCompatibility();
  return logged_in_;
}
void User::LogOut() {
  StayOut(true);
  std::lock_guard<std::mutex> lock(mutex_);
  ResetOnlineCompatibility();
  logged_in_ = false;
  info_ = UserInfo();
  host::log("slippi: logged out (user.json left in place)");
}
std::vector<std::string> User::GetUserChatMessages() const { UserInfo me = GetUserInfo(); return me.chat_messages.size() == 16 ? me.chat_messages : GetDefaultChatMessages(); }
std::vector<std::string> User::GetDefaultChatMessages() {
  return {"ggs", "one more", "brb", "good luck", "well played", "that was fun", "thanks", "too good",
          "sorry", "my b", "lol", "wow", "gotta go", "one sec", "let's play again later", "bad connection"};
}

DirectCodes::DirectCodes(std::string path) : path_(std::move(path)) { Load(); }
void DirectCodes::Load() {
  codes_.clear();
  std::ifstream f(path_);
  if (!f) return;
  try {
    json j = json::parse(f);
    // A code holding U+FFFD (EF BF BD) is one the Linux build before 0.9.53 saved as raw Shift-JIS:
    // it can only autofill as garbled letters, so it is dropped here and gone at the next save.
    int dropped = 0;
    if (j.is_array()) for (auto& e : j) {
      std::string c = e.is_object() ? str_or(e, "connectCode", "") : e.is_string() ? e.get<std::string>() : "";
      if (c.find("\xEF\xBF\xBD") != std::string::npos) { ++dropped; continue; }
      if (!c.empty()) codes_.push_back(c);
    }
    if (dropped) host::log("slippi: %d saved connect codes in %s were unreadable (saved by an older Linux build) and were dropped",
                           dropped, std::filesystem::u8path(path_).filename().u8string().c_str());
  } catch (...) {}
}
void DirectCodes::Save() {
  json j = json::array();
  for (auto& c : codes_) j.push_back({{"connectCode", c}, {"lastPlayed", ""}});
  std::ofstream f(path_);
  if (f) f << j.dump(2);
}
std::string DirectCodes::get(int index) const { return index >= 0 && index < (int)codes_.size() ? codes_[index] : "1"; }
void DirectCodes::AddOrUpdateCode(const std::string& code) {
  codes_.erase(std::remove(codes_.begin(), codes_.end(), code), codes_.end());
  codes_.insert(codes_.begin(), code);
  Save();
}

// ---------------------------------------------------------------- netplay client
NetplayClient::NetplayClient(std::vector<std::string> addrs, std::vector<uint16_t> ports, uint8_t remote_player_count, uint16_t local_port,
                             bool is_decider, uint8_t player_idx, const std::vector<int8_t>& partner_of, bool keep_trying)
    : lobby_(std::make_unique<LobbyNet>(*this)), keep_trying_(keep_trying) {
  host::log("slippi: netplay client: decider %d, player index %u, %u remote players", is_decider, player_idx, remote_player_count);
  is_decider_ = is_decider;
  // Every per-remote array here has REMOTE_PLAYER_MAX entries and every per-player one
  // PLAYER_COUNT_MAX; a count or index past them (or past the address lists) is never used.
  player_idx_ = player_idx;
  if (player_idx >= PLAYER_COUNT_MAX) {
    host::log("slippi: netplay client: invalid player index %u", player_idx);
    status_.store(ConnectStatus::FAILED);
    return;
  }
  for (int i = 0, j = 0; i < REMOTE_PLAYER_MAX; ++i, ++j) {
    if (j == player_idx) ++j;
    match_info_.remote[i] = PlayerSelections();
    match_info_.remote[i].player_idx = (uint8_t)j;
    last_frame_acked_[i] = 0;
  }
  const int heads = lobby_->Setup(partner_of, remote_player_count);   // lobby: guests share their PC's connection
  const size_t usable = std::min<size_t>({(size_t)heads, (size_t)REMOTE_PLAYER_MAX, addrs.size(), ports.size()});
  if (usable != (size_t)heads) {
    host::log("slippi: netplay client: %d remote PCs asked, %zu usable", heads, usable);
    if (!lobby_->HasPartners()) remote_player_count = (uint8_t)usable;
    else { status_.store(ConnectStatus::FAILED); return; }
  }
  remote_player_count_ = remote_player_count;
  ENetAddress local_addr;
  ENetAddress* local = nullptr;
  if (local_port > 0) { local_addr.host = ENET_HOST_ANY; local_addr.port = local_port; local = &local_addr; }
  client_ = enet_host_create(local, 10, 3, 0, 0);
  if (!client_) { host::log("slippi: cannot create ENet client"); status_.store(ConnectStatus::FAILED); return; }
  if (test_loss_pct() > 0) {
    client_->intercept = test_loss_intercept;
    host::log("slippi: MELEE_NET_LOSS_PCT: dropping %u%% of received datagrams (testing)", test_loss_pct());
  }
  for (int i = 0; i < remote_player_count; ++i) {
    player_active_[match_info_.remote[i].player_idx].store(true, std::memory_order_release);   // guests too
    if (!lobby_->IsHead(i)) continue;
    const size_t k = server_.size();
    ENetAddress addr;
    enet_address_set_host(&addr, addrs[k].c_str());
    addr.port = ports[k];
    ENetPeer* peer = enet_host_connect(client_, &addr, 3, 0);
    server_.push_back(peer);
    if (!peer) { host::log("slippi: cannot create peer"); continue; }
    ActiveConnectionInfo info;
    info.player_idx = match_info_.remote[i].player_idx;
    active_connections_[peer_key(peer)][peer] = info;
  }
  status_.store(ConnectStatus::INITIATED, std::memory_order_release);
  thread_ = std::thread(&NetplayClient::ThreadFunc, this);
  suggestions::set_transform(adapter_report_pad);
  host::gcadapter_set_report_callback(send_suggestion_for_adapter_report);
  { std::lock_guard<std::mutex> lk(g_suggestion_sink_mutex); g_suggestion_sink = this; }
}

NetplayClient::~NetplayClient() {
  { std::lock_guard<std::mutex> lk(g_suggestion_sink_mutex); if (g_suggestion_sink == this) g_suggestion_sink = nullptr; }
  do_loop_.store(false);
  if (client_) wakeup_thread(client_);
  if (thread_.joinable()) thread_.join();
  if (!server_.empty()) Disconnect();
  if (client_) { enet_host_destroy(client_); client_ = nullptr; }
  host::log("slippi: netplay client cleanup complete");
}

// How far ahead of this side a player's game is, from when its newest pad came: what time sync reads.
void NetplayClient::NoteRemoteFrame(uint8_t pidx, int32_t frame, uint64_t cur_time) {
  // The game thread writes the frame timing when it sends its pad and reads the offsets for
  // time sync: both sides under timing_mutex_.
  std::lock_guard<std::mutex> lk(timing_mutex_);
  FrameTiming timing = last_frame_timing_[pidx];
  if (!has_game_started_) { timing.frame = 0; timing.time_us = cur_time; }
  if (frame > remote_arrival_[pidx].frame) remote_arrival_[pidx] = {frame, cur_time};
  int64_t opponent_send_time_us = (int64_t)cur_time - (int64_t)(ping_us_[pidx].load(std::memory_order_relaxed) / 2);
  int64_t frame_diff_offset_us = 16683 * (int64_t)(timing.frame - frame);
  int64_t time_offset_us = opponent_send_time_us - (int64_t)timing.time_us + frame_diff_offset_us;
  auto& fod = frame_offset_data_[pidx];
  if ((int)fod.buf.size() < ONLINE_LOCKSTEP_INTERVAL) fod.buf.push_back((int32_t)time_offset_us);
  else fod.buf[fod.idx] = (int32_t)time_offset_us;
  fod.idx = (fod.idx + 1) % ONLINE_LOCKSTEP_INTERVAL;
}

void NetplayClient::OnData(Packet& packet, ENetPeer* peer) {
  uint8_t mid = 0;
  if (!(packet >> mid)) { host::log("slippi: empty netplay packet"); return; }
  switch (mid) {
    case NP_MSG_SLIPPI_PAD: {
      uint64_t cur_time = time_us();
      int32_t frame, checksum_frame; uint32_t checksum; uint8_t packet_player_port;
      if (!(packet >> frame) || !(packet >> packet_player_port) || !(packet >> checksum_frame) || !(packet >> checksum)) { host::log("slippi: pad packet too small"); break; }
      uint8_t pidx = PlayerIdxFromPort(packet_player_port);
      if (pidx >= remote_player_count_ || packet_player_port >= PLAYER_COUNT_MAX) { host::log("slippi: pad packet with invalid player idx %u", pidx); break; }
      // The other players have been told which inputs this side has for a dropped player: that can't change any more
      if (!player_active_[packet_player_port].load(std::memory_order_acquire)) break;
      const int32_t wire_frame = frame;
      if (!lobby_->OurRound(&frame)) break;   // lobby: another round's
      int conn_idx = 0;
      for (int i = 0; i < (int)server_.size(); ++i)
        if (peer->address.host == server_[i]->address.host && peer->address.port == server_[i]->address.port) { conn_idx = i; break; }
      std::string key = peer_key(peer);
      int live = 0; bool current_active = false;
      for (auto& c : active_connections_[key]) { if (c.second.is_disconnected) continue; if (c.first == peer) current_active = true; ++live; }
      if (current_active && live > 1 && player_idx_ < packet_player_port) {
        server_[conn_idx] = peer;
        for (auto& c : active_connections_[key]) {
          if (c.first == peer || c.second.is_disconnected) continue;
          enet_peer_disconnect(c.first, 0);
          c.second.is_disconnected = true;
        }
      }
      NoteRemoteFrame(pidx, frame, cur_time);
      int64_t inputs_to_copy;
      {
        std::lock_guard<std::mutex> lk(pad_mutex_);
        if (lobby_->Wire(frame) != wire_frame) break;   // lobby: a round began since
        const int32_t head = remote_pad_queue_[pidx].empty() ? 0 : remote_pad_queue_[pidx].front()->frame;
        const auto received = receive::PadInputs(frame, packet.size(), head, [&](int32_t f, int64_t i) {
          AddRemotePad(pidx, f, packet.data() + receive::PAD_PACKET_OFFSET + i * PAD_WIRE_SIZE);
        });
        inputs_to_copy = received.inputs;
        if (received.error == receive::PadError::TooSmall) { host::log("slippi: pad packet too small for %lld inputs", (long long)inputs_to_copy); break; }
        if (received.error == receive::PadError::TooMany) { host::log("slippi: pad packet with too many frames (%lld)", (long long)inputs_to_copy); break; }
        remote_checksums_[pidx] = {checksum_frame, checksum};
      }
      // Input suggestions check the other player's suggestions against their real inputs
      for (int64_t i = inputs_to_copy - 1; i >= 0; --i)
        suggestions::on_remote_input(pidx, (int32_t)(frame - i), packet.data() + receive::PAD_PACKET_OFFSET + i * PAD_WIRE_SIZE);
      if (inputs_to_copy > 0) {
        Packet ack;
        ack << (uint8_t)NP_MSG_SLIPPI_PAD_ACK << wire_frame << player_idx_;
        ENetPacket* epac = enet_packet_create(ack.data(), ack.size(), ENET_PACKET_FLAG_UNSEQUENCED);
        enet_peer_send(peer, 2, epac);
      }
      break;
    }
    case NP_MSG_CRT_PADS: lobby_->OnPads(packet, peer, time_us()); break;
    case NP_MSG_SLIPPI_PAD_ACK: {
      std::lock_guard<std::mutex> lk(ack_mutex_);
      int32_t frame; uint8_t packet_player_port;
      if (!(packet >> frame) || !(packet >> packet_player_port)) { host::log("slippi: ack packet too small"); break; }
      uint8_t pidx = PlayerIdxFromPort(packet_player_port);
      if (pidx >= remote_player_count_) break;
      if (!lobby_->OurRound(&frame, true)) break;   // lobby: another round's
      last_frame_acked_[pidx] = std::max(last_frame_acked_[pidx], frame);
      auto& timers = ack_timers_[pidx];
      while (!timers.empty() && timers.front().frame < frame) timers.pop_front();
      if (timers.empty() || timers.front().frame != frame) break;
      uint64_t send_time = timers.front().time_us;
      timers.pop_front();
      const uint64_t ping = time_us() - send_time;
      ping_us_[pidx].store(ping, std::memory_order_relaxed);
      ping_sample_sum_us_.fetch_add(ping, std::memory_order_relaxed);
      ping_sample_count_.fetch_add(1, std::memory_order_relaxed);
      if (pidx == 0) last_ping_ms_.store((uint32_t)(ping / 1000), std::memory_order_relaxed);
      remote_ping_ms_[pidx].store((uint32_t)(ping / 1000), std::memory_order_relaxed);
      remote_count_seen_.store(remote_player_count_, std::memory_order_relaxed);
      if (frame % 600 == 0 && pidx == 0) host::log("slippi: ping %llu ms", (unsigned long long)(ping / 1000));
      // With more than one other player the line above is only the first one's: the others each get a line, so
      // a match where one player's connection is much slower can be told from the log.
      if (frame % 600 == 0 && pidx > 0)
        host::log("slippi: ping %llu ms to remote %d of %d", (unsigned long long)(ping / 1000), pidx + 1, (int)remote_player_count_);
      break;
    }
    case NP_MSG_SLIPPI_MATCH_SELECTIONS: {
      auto s = ReadSelections(packet);
      if (!s->error) {
        uint8_t idx = PlayerIdxFromPort(s->player_idx);
        if (idx >= remote_player_count_) break;
        host::log("slippi: received selections from player %u (char %u color %u stage %u)", s->player_idx, s->character_id, s->character_color, s->stage_id);
        {
          std::scoped_lock lock(selection_mutex_, timing_mutex_, pad_mutex_);
          if (lobby_->InRound()) remote_game_started_[idx] = false;   // lobby: BeginRound has cleared the inputs; these are the round's
          const bool was_running = remote_game_started_[idx];
          receive::Selections(*s, match_info_.remote[idx], remote_game_started_, idx,
            remote_pad_queue_[idx]);
          if (was_running) remote_pad_history_[idx].clear();
          has_game_started_ = false;
        }
        suggestions::reset_remote(idx);
      }
      break;
    }
    case NP_MSG_SLIPPI_CHAT_MESSAGE: {
      auto s = ReadChatMessage(packet);
      if (!s->error) { std::lock_guard<std::mutex> lk(chat_mutex_); remote_chat_message_selection_ = std::move(s); }
      break;
    }
    case NP_MSG_MU_BUILD: {
      // 'M' 'U' 'B' version, player port, mod view, fingerprint length + bytes, name length + bytes, then
      // capabilities: 1 takes early pads, 2 answers pre-match pings, 4 the Static engine (this port's Recomp,
      // or Melee Unlocked's Legacy). Melee Unlocked sends more after it; only these are read here.
      uint8_t m, u, b, version, port, mod_view, fp_len, name_len = 0, caps = 0;
      if (!(packet >> m >> u >> b >> version >> port >> mod_view >> fp_len) || m != 'M' || u != 'U' || b != 'B' || version != 1) {
        host::log("slippi: invalid build message");
        break;
      }
      for (uint8_t i = 0; i < fp_len; ++i) { uint8_t ch; if (!(packet >> ch)) break; }
      if (packet >> name_len) for (uint8_t i = 0; i < name_len; ++i) { uint8_t ch; if (!(packet >> ch)) break; }
      if (!(packet >> caps)) caps = 0;
      const uint8_t pidx = PlayerIdxFromPort(port);
      if (pidx >= remote_player_count_) { host::log("slippi: build message with invalid player idx %u", pidx); break; }
      {
        std::lock_guard<std::mutex> lk(build_mutex_);
        remote_build_[pidx] = {true, (caps & 1) != 0, (caps & 2) != 0, (caps & 4) != 0};
      }
      host::log("slippi: player %u runs Melee Unlocked's netplay extensions (%s, %s, %s)", (unsigned)port + 1,
                mod_view ? "a mod" : "the retail game", (caps & 1) ? "takes early inputs" : "no early inputs",
                (caps & 4) ? "Static engine" : "Source Port / Native");
      if (caps & 2) SendPrematchPing();   // at once: a match set up right after connecting needs a ping now
      break;
    }
    case NP_MSG_MU_EARLY_PAD: {
      // 'M' 'U' 'E' version, player port, target pad frame, the eight pad bytes. Taken only from a peer
      // that announced early inputs, and only while this side uses them.
      uint8_t m, u, e, version, port;
      int32_t target = 0;
      if (!(packet >> m >> u >> e >> version >> port >> target) || m != 'M' || u != 'U' || e != 'E' || version != 1) {
        host::log("slippi: invalid early input message");
        break;
      }
      uint8_t pad[host::early_input::kPadBytes];
      bool ok = true;
      for (uint8_t& byte : pad) if (!(packet >> byte)) { ok = false; break; }
      if (!ok) { host::log("slippi: early input message too small"); break; }
      // Ours, after the pad, in a lobby match: the sender's count, so an update that arrives out of order does not
      // replace a newer one. Absent from Melee Unlocked's builds and our older ones: 0.
      uint32_t seq = 0;
      if (!(packet >> seq)) seq = 0;
      const uint8_t pidx = PlayerIdxFromPort(port);
      if (pidx >= remote_player_count_) break;
      {
        std::lock_guard<std::mutex> lk(build_mutex_);
        if (!remote_build_[pidx].early_pads) break;
      }
      if (!online::early_inputs_accept()) break;
      if (!lobby_->OurRound(&target)) break;
      host::early_input::clamp_rest(pad);
      {
        std::lock_guard<std::mutex> lk(pad_mutex_);
        early_pads_[pidx].add(target, pad, seq);
      }
      host::early_input::note_received();
      break;
    }
    case NP_MSG_MU_PING: {
      // 'M' 'U' 'P' version, kind (0 request, 1 reply), sender port, the requester's time stamp (us).
      uint8_t m, u, pc, version, kind, port;
      uint32_t stamp = 0;
      if (!(packet >> m >> u >> pc >> version >> kind >> port >> stamp) || m != 'M' || u != 'U' || pc != 'P' || version != 1) break;
      const uint8_t pidx = PlayerIdxFromPort(port);
      if (pidx >= remote_player_count_) break;
      if (kind == 0) {
        Packet p;
        p << (uint8_t)NP_MSG_MU_PING << (uint8_t)'M' << (uint8_t)'U' << (uint8_t)'P' << (uint8_t)1 << (uint8_t)1 << player_idx_ << stamp;
        Send(p);   // network thread: straight out
      } else if (pidx == 0 && (uint32_t)time_us() - stamp < 2000000u) {
        prematch_samples_.push_back(((uint32_t)time_us() - stamp) / 1000);
        while (prematch_samples_.size() > 9) prematch_samples_.pop_front();
        std::vector<uint32_t> s(prematch_samples_.begin(), prematch_samples_.end());
        std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
        const uint32_t was = prematch_ping_ms_.exchange(std::max<uint32_t>(1, s[s.size() / 2]), std::memory_order_relaxed);
        if (!was) host::log("slippi: pre-match ping %u ms", s[s.size() / 2]);
      }
      break;
    }
    case NP_MSG_SLIPPI_PAD_SUGGESTION: {
      uint8_t port; int32_t target_frame; uint32_t seq;
      if (!(packet >> port) || !(packet >> target_frame) || !(packet >> seq)) { host::log("slippi: input suggestion packet too small"); break; }
      constexpr size_t pad_offset = 10;   // message id, port, target frame and seq come first
      if (packet.size() < pad_offset + PAD_INPUT_SIZE) { host::log("slippi: input suggestion packet too small for its pad"); break; }
      const uint8_t pidx = PlayerIdxFromPort(port);
      if (pidx >= remote_player_count_) break;
      if (!lobby_->OurRound(&target_frame)) break;
      suggestions::on_remote_suggestion(pidx, target_frame, seq, packet.data() + pad_offset);
      break;
    }
    case NP_MSG_SLIPPI_PLAYER_DROP: {
      uint8_t sender, dropped, count; int32_t last_frame;
      if (!(packet >> sender) || !(packet >> dropped) || !(packet >> last_frame) || !(packet >> count)) { host::log("slippi: player drop packet too small"); break; }
      constexpr size_t inputs_offset = 8;   // message id, ports, last frame and count come first
      if (packet.size() < inputs_offset + (size_t)count * PAD_WIRE_SIZE) { host::log("slippi: player drop packet too small for its inputs"); break; }
      if (sender == player_idx_ || sender == dropped || last_frame < 0 || sender >= PLAYER_COUNT_MAX || dropped >= PLAYER_COUNT_MAX ||
          PlayerIdxFromPort(sender) >= remote_player_count_ || PlayerIdxFromPort(dropped) >= remote_player_count_) {
        host::log("slippi: invalid player drop packet (sender %u, dropped %u, last frame %d)", sender, dropped, last_frame);
        break;
      }
      const bool our_round = lobby_->OurRound(&last_frame);
      // The others take care of removing this side if it is about us. A player already lost has no
      // say, or two players who lost each other would take each other out.
      if (dropped == player_idx_ || !player_active_[sender].load(std::memory_order_acquire)) break;
      // Losing a player to anyone means losing them to everyone, even while still connected to them.
      // This also reports what this side has for them to the other players.
      ForceDisconnectPlayer(dropped);
      ProcessPlayerDrops();
      const int32_t despawn = despawn_frames_[dropped].load(std::memory_order_acquire);
      if (despawn != 0) {
        // Already settled. A newer input here leaves the players that got it in time disagreeing; the
        // desync detection ends the game if that comes to matter.
        if (last_frame + DROP_DESPAWN_FRAMES > despawn)
          host::log("slippi: report about player %u came too late (last frame %d, despawn frame %d)", dropped, last_frame, despawn);
        break;
      }
      if (!our_round) break;   // its inputs are another round's
      AddPlayerDropReportInputs(PlayerIdxFromPort(dropped), last_frame, count, packet.data() + inputs_offset);
      break;
    }
    case NP_MSG_SLIPPI_CONN_SELECTED: break;
    case NP_MSG_SLIPPI_COMPLETE_STEP: break;   // Ranked game prep: no Ranked in this build
    case NP_MSG_SLIPPI_SYNCED_STATE: break;    // Ranked tiebreak recovery: no Ranked in this build
    default: host::log("slippi: unknown netplay message %u", mid); break;
  }
}

void NetplayClient::WriteSelections(Packet& p, const PlayerSelections& s) {
  p << (uint8_t)NP_MSG_SLIPPI_MATCH_SELECTIONS << s.character_id << s.character_color << s.is_character_selected << s.player_idx
    << s.stage_id << s.is_stage_selected << s.rng_offset << s.team_id << s.alt_stage_mode;
}
std::unique_ptr<PlayerSelections> NetplayClient::ReadSelections(Packet& p) {
  auto s = std::make_unique<PlayerSelections>();
  if (!(p >> s->character_id >> s->character_color >> s->is_character_selected >> s->player_idx >> s->stage_id >> s->is_stage_selected
        >> s->rng_offset >> s->team_id >> s->alt_stage_mode)) { host::log("slippi: invalid selection packet"); s->error = true; }
  return s;
}
std::unique_ptr<PlayerSelections> NetplayClient::ReadChatMessage(Packet& p) {
  auto s = std::make_unique<PlayerSelections>();
  if (!(p >> s->message_id) || !(p >> s->player_idx)) { s->error = true; return s; }
  // The game shows who sent the message by this port as is, so it has to be one of the remote players
  if (s->player_idx == player_idx_ || PlayerIdxFromPort(s->player_idx) >= remote_player_count_) {
    host::log("slippi: chat message with invalid player port %u", s->player_idx);
    s->error = true;
    return s;
  }
  static const int allowed[] = {136, 129, 130, 132, 34, 40, 33, 36, 72, 66, 68, 65, 24, 18, 20, 17, CHAT_MSG_CHAT_DISABLED};
  bool ok = false;
  for (int a : allowed) if (a == s->message_id) ok = true;
  if (!ok) { host::log("slippi: invalid chat message %d", s->message_id); s->error = true; }
  return s;
}

void NetplayClient::Send(Packet& packet) {
  for (size_t i = 0; i < server_.size(); ++i) {
    auto conn = active_connections_.find(peer_key(server_[i]));
    if (conn != active_connections_.end()) {
      auto p = conn->second.find(server_[i]);
      if (p != conn->second.end() && p->second.is_disconnected) continue;
    }
    uint8_t mid = packet.data()[0];
    enet_uint32 flags = ENET_PACKET_FLAG_RELIABLE;
    uint8_t channel = 0;
    if (mid == NP_MSG_SLIPPI_PAD || mid == NP_MSG_SLIPPI_PAD_ACK || mid == NP_MSG_SLIPPI_PAD_SUGGESTION ||
        mid == NP_MSG_MU_EARLY_PAD || mid == NP_MSG_MU_PING) { flags = ENET_PACKET_FLAG_UNSEQUENCED; channel = 1; }
    ENetPacket* epac = enet_packet_create(packet.data(), packet.size(), flags);
    enet_peer_send(server_[i], channel, epac);
  }
}

void NetplayClient::Disconnect() {
  status_.store(ConnectStatus::DISCONNECTED, std::memory_order_release);
  if (active_connections_.empty()) return;
  for (auto& conn : active_connections_)
    for (auto& peer : conn.second) enet_peer_disconnect(peer.first, pending_disconnect_reason_.load(std::memory_order_acquire));
  ENetEvent ev;
  while (enet_host_service(client_, &ev, 3000) > 0) {
    if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
    else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) host::log("slippi: got peer disconnect");
  }
  for (auto& conn : active_connections_) for (auto& peer : conn.second) enet_peer_reset(peer.first);
  active_connections_.clear();
  for (auto& a : player_active_) a.store(false, std::memory_order_release);
  server_.clear();
}

void NetplayClient::SendAsync(std::unique_ptr<Packet> packet) {
  if (status_.load(std::memory_order_acquire) == ConnectStatus::DISCONNECTED) return;
  { std::lock_guard<std::mutex> lk(async_mutex_);
    async_queue_.push_back(std::move(packet));
  }
  wakeup_thread(client_);
}

// A lobby match's connection as it goes (LinkProgress): written by the connecting client's thread.
static std::atomic<int> g_link_try{0}, g_link_pcs{0};
static std::atomic<uint32_t> g_link_connected{0};
static std::atomic<uint16_t> g_link_relay_port[REMOTE_PLAYER_MAX] = {};
void NetplayClient::SetRelayPort(int slot, uint16_t port) {
  if (slot >= 0 && slot < REMOTE_PLAYER_MAX) g_link_relay_port[slot].store(port, std::memory_order_release);
}
bool NetplayClient::LinkProgress(int* try_no, uint32_t* connected, int* pcs) {
  const int t = g_link_try.load(std::memory_order_acquire);
  if (try_no) *try_no = t;
  if (connected) *connected = g_link_connected.load(std::memory_order_acquire);
  if (pcs) *pcs = g_link_pcs.load(std::memory_order_acquire);
  return t > 0;
}

void NetplayClient::ThreadFunc() {
  uint64_t start_time = time_ms();
  const uint64_t timeout = 8000;
  int try_no = 1;
  if (keep_trying_) {
    g_link_connected.store(0, std::memory_order_release);
    g_link_pcs.store((int)server_.size(), std::memory_order_release);
    g_link_try.store(1, std::memory_order_release);
  }
  // One connection per other PC (server_; a PC's guests have none).
  std::vector<bool> connections(server_.size(), false);
  std::vector<ENetAddress> remote_addrs;
  for (size_t i = 0; i < server_.size(); ++i) remote_addrs.push_back(server_[i]->address);

  while (status_.load(std::memory_order_acquire) == ConnectStatus::INITIATED) {
    ENetEvent ev;
    int net = enet_host_service(client_, &ev, 500);
    if (net > 0) {
      switch (ev.type) {
        case ENET_EVENT_TYPE_RECEIVE: {
          if (!ev.peer) break;
          Packet rpac(ev.packet->data, ev.packet->dataLength);
          OnData(rpac, ev.peer);
          enet_packet_destroy(ev.packet);
          break;
        }
        case ENET_EVENT_TYPE_DISCONNECT:
          if (ev.peer) host::log("slippi: peer disconnected while connecting");
          // A lobby match: a PC that was reached and went away again is asked again with the others.
          if (ev.peer && keep_trying_)
            for (size_t i = 0; i < server_.size(); ++i)
              if (connections[i] && server_[i] == ev.peer) {
                connections[i] = false;
                if (i < 32) g_link_connected.fetch_and(~(1u << i), std::memory_order_acq_rel);
              }
          break;
        case ENET_EVENT_TYPE_CONNECT: {
          if (!ev.peer) break;
          disable_packet_throttle_drops(ev.peer);
          int early_idx = 0;
          for (int i = 0; i < (int)remote_addrs.size(); ++i)
            if (remote_addrs[i].host == ev.peer->address.host && remote_addrs[i].port == ev.peer->address.port) { early_idx = i; break; }
          ActiveConnectionInfo info;
          info.player_idx = match_info_.remote[lobby_->RemoteOfConnection(early_idx)].player_idx;
          active_connections_[peer_key(ev.peer)][ev.peer] = info;
          player_active_[info.player_idx].store(true, std::memory_order_release);
          bool already = false;
          for (size_t i = 0; i < server_.size(); ++i)
            if (connections[i] && ev.peer->address.host == server_[i]->address.host && ev.peer->address.port == server_[i]->address.port) { server_[i] = ev.peer; already = true; break; }
          if (already) break;
          // Exact address first: several players can share one host (local multi-instance
          // tests, or a LAN behind one address), and matching the host alone would hand this
          // peer another player's slot. Falls back to the host alone as before.
          int slot = -1;
          for (size_t i = 0; i < server_.size() && slot < 0; ++i)
            if (!connections[i] && remote_addrs[i].host == ev.peer->address.host && remote_addrs[i].port == ev.peer->address.port) slot = (int)i;
          for (size_t i = 0; i < server_.size() && slot < 0; ++i)
            if (!connections[i] && remote_addrs[i].host == ev.peer->address.host) slot = (int)i;
          if (slot >= 0) {
            host::log("slippi: connected to peer");
            server_[slot] = ev.peer;
            connections[slot] = true;
            if (keep_trying_ && slot < 32) g_link_connected.fetch_or(1u << slot, std::memory_order_acq_rel);
          }
          break;
        }
        default: break;
      }
    }
    bool all = true;
    for (size_t i = 0; i < connections.size(); ++i) if (!connections[i]) all = false;
    if (all) {
      client_->intercept = intercept_callback;
      host::log("slippi: online connection successful");
      if (keep_trying_) g_link_try.store(0, std::memory_order_release);
      connected_at_ms_.store(time_ms(), std::memory_order_release);
      status_.store(ConnectStatus::CONNECTED, std::memory_order_release);
      SendBuild();
      break;
    }
    // The relay was agreed for a PC not reached: it is asked at its stand-in on this PC from now on, with ENet's
    // smallest packet size (a relayed packet must fit a room message).
    if (keep_trying_ && do_loop_.load())
      for (size_t i = 0; i < connections.size() && i < (size_t)REMOTE_PLAYER_MAX; ++i) {
        const uint16_t port = g_link_relay_port[i].load(std::memory_order_acquire);
        ENetAddress loop;
        enet_address_set_host(&loop, "127.0.0.1");
        if (connections[i] || !port || (remote_addrs[i].host == loop.host && remote_addrs[i].port == port)) continue;
        if (server_[i]) {
          auto conn = active_connections_.find(peer_key(server_[i]));
          if (conn != active_connections_.end()) conn->second.erase(server_[i]);
          enet_peer_reset(server_[i]);
        }
        remote_addrs[i].host = loop.host;
        remote_addrs[i].port = port;
        client_->mtu = ENET_PROTOCOL_MINIMUM_MTU;
        relayed_.store(true, std::memory_order_release);
        host::log("slippi: remote PC %zu of %zu is reached through the room's relay from now on", i + 1, connections.size());
        ENetPeer* peer = enet_host_connect(client_, &remote_addrs[i], 3, 0);
        if (!peer) { host::log("slippi: cannot create peer"); continue; }
        server_[i] = peer;
        ActiveConnectionInfo info;
        info.player_idx = match_info_.remote[lobby_->RemoteOfConnection((int)i)].player_idx;
        active_connections_[peer_key(peer)][peer] = info;
        start_time = time_ms();
      }
    // A lobby match (the user, 2026-12-23): no giving up after 8 seconds. Each PC not reached is asked again from the
    // same port (the other side does the same, so both keep opening the way through their routers), the PCs already
    // connected stay connected, and the try's number goes up for the window on the stage select. It ends when every
    // PC is reached, or when the match is called off there (the client is dropped: do_loop_).
    if (keep_trying_ && do_loop_.load() && time_ms() - start_time >= timeout) {
      for (size_t i = 0; i < connections.size(); ++i) {
        if (connections[i]) continue;
        char ip[64] = "?";
        enet_address_get_host_ip(&remote_addrs[i], ip, sizeof ip);
        host::log("slippi: try %d: no connection to remote PC %zu of %zu at %s:%u after %llu ms (ENet state %d); trying again", try_no,
                  i + 1, connections.size(), ip, (unsigned)remote_addrs[i].port, (unsigned long long)(time_ms() - start_time),
                  server_[i] ? (int)server_[i]->state : -1);
        if (server_[i]) {
          auto conn = active_connections_.find(peer_key(server_[i]));
          if (conn != active_connections_.end()) conn->second.erase(server_[i]);
          enet_peer_reset(server_[i]);
        }
        ENetPeer* peer = enet_host_connect(client_, &remote_addrs[i], 3, 0);
        if (!peer) { host::log("slippi: cannot create peer"); continue; }
        server_[i] = peer;
        ActiveConnectionInfo info;
        info.player_idx = match_info_.remote[lobby_->RemoteOfConnection((int)i)].player_idx;
        active_connections_[peer_key(peer)][peer] = info;
      }
      start_time = time_ms();
      g_link_try.store(++try_no, std::memory_order_release);
      continue;
    }
    if (time_ms() - start_time >= timeout || !do_loop_.load()) {
      for (size_t i = 0; i < connections.size(); ++i)
        if (!connections[i]) {
          failed_connections_.push_back(lobby_->RemoteOfConnection((int)i));
          // What was tried, for a report of "we could not get into a match": the address, how long, and how far
          // ENet got with it (state 1 = still asking, nothing came back; 0 = it gave up).
          char ip[64] = "?";
          enet_address_get_host_ip(&remote_addrs[i], ip, sizeof ip);
          host::log("slippi: no connection to remote PC %zu of %zu at %s:%u after %llu ms (ENet state %d)", i + 1, connections.size(),
                    ip, (unsigned)remote_addrs[i].port, (unsigned long long)(time_ms() - start_time),
                    server_[i] ? (int)server_[i]->state : -1);
        }
      if (keep_trying_) g_link_try.store(0, std::memory_order_release);
      status_.store(ConnectStatus::FAILED, std::memory_order_release);
      host::log("slippi: online connection failed");
      return;
    }
  }

  // Test only. MELEE_NET_LAG_MS=N holds every received match packet for N ms before it is handled,
  // so two instances on one machine (tools/online_pair.py) see the late inputs that cause rollbacks,
  // which a loopback connection never produces. Unset, as it always is for a player, nothing changes.
  static const uint64_t lag_ms = [] {
    const char* s = std::getenv("MELEE_NET_LAG_MS");
    const long v = s ? std::atol(s) : 0;
    if (v > 0) host::log("slippi: MELEE_NET_LAG_MS: holding received packets %ld ms (testing)", v);
    return v > 0 ? (uint64_t)v : 0;
  }();
  // MELEE_NET_JITTER_MS=J (test only, with the lag): each packet is held lag + 0..J ms, never
  // overtaking the one before it, so the arrival times vary as on a real connection.
  static const uint64_t jitter_ms = [] {
    const char* s = std::getenv("MELEE_NET_JITTER_MS");
    const long v = s ? std::atol(s) : 0;
    if (v > 0) host::log("slippi: MELEE_NET_JITTER_MS: up to %ld ms more per packet (testing)", v);
    return v > 0 ? (uint64_t)v : 0;
  }();
  uint64_t jitter_state = 0x9E3779B97F4A7C15ull ^ (uint64_t)time_ms();
  struct Held { uint64_t due; std::vector<uint8_t> data; ENetPeer* peer; };
  std::deque<Held> held;
  auto deliver_due = [&] {
    while (!held.empty() && held.front().due <= time_ms()) {
      Packet rpac(held.front().data.data(), held.front().data.size());
      OnData(rpac, held.front().peer);
      held.pop_front();
    }
  };

  uint64_t next_ping_ms = 0;
  while (do_loop_.load()) {
    if (status_.load(std::memory_order_acquire) == ConnectStatus::DISCONNECTED) break;
    deliver_due();
    if (status_.load(std::memory_order_acquire) == ConnectStatus::CONNECTED && time_ms() >= next_ping_ms) {
      next_ping_ms = time_ms() + 100;
      SendPrematchPing();
      uint32_t rtt = 0;
      for (size_t i = 0; i < server_.size(); ++i)
        if (server_[i]) rtt = std::max<uint32_t>(rtt, std::max<uint32_t>(1, server_[i]->roundTripTime));
      connection_ping_ms_.store(rtt, std::memory_order_relaxed);
    }
    const bool waiting_on_player_drop = ProcessPlayerDrops();
    for (auto& conn : active_connections_) {
      for (auto& peer : conn.second) {
        if (peer.second.is_disconnected || player_active_[peer.second.player_idx].load(std::memory_order_acquire)) continue;
        enet_peer_disconnect(peer.first, pending_disconnect_reason_.load(std::memory_order_acquire));
        peer.second.is_disconnected = true;
      }
    }
    ENetEvent ev;
    // Everyone can be halted waiting on a dropped player, and then no packet arrives to wake this up
    int net = enet_host_service(client_, &ev, !held.empty() ? 1 : waiting_on_player_drop ? 10 : 250);
    for (;;) {
      std::unique_ptr<Packet> p;
      { std::lock_guard<std::mutex> lk(async_mutex_); if (async_queue_.empty()) break; p = std::move(async_queue_.front()); async_queue_.pop_front(); }
      Send(*p);
    }
    if (net <= 0) continue;
    switch (ev.type) {
      case ENET_EVENT_TYPE_RECEIVE: {
        if (lag_ms) {
          uint64_t due = time_ms() + lag_ms;
          if (jitter_ms) {
            jitter_state ^= jitter_state << 13; jitter_state ^= jitter_state >> 7; jitter_state ^= jitter_state << 17;
            due += jitter_state % (jitter_ms + 1);
            if (!held.empty() && due < held.back().due) due = held.back().due;
          }
          held.push_back({due, std::vector<uint8_t>(ev.packet->data, ev.packet->data + ev.packet->dataLength), ev.peer});
          enet_packet_destroy(ev.packet);
          break;
        }
        Packet rpac(ev.packet->data, ev.packet->dataLength);
        OnData(rpac, ev.peer);
        enet_packet_destroy(ev.packet);
        break;
      }
      case ENET_EVENT_TYPE_DISCONNECT: {
        held.clear();   // their peer is going away; nothing held for it may be handled after
        std::string key = peer_key(ev.peer);
        if (active_connections_.count(key) && active_connections_[key].count(ev.peer)) active_connections_[key][ev.peer].is_disconnected = true;
        bool all_peers_gone = AreAllPeersDisconnectedForKey(key);
        bool connected_client = false;
        for (size_t i = 0; i < server_.size(); ++i)
          if (ev.peer->address.host == server_[i]->address.host && ev.peer->address.port == server_[i]->address.port) connected_client = true;
        // Only a port actually connected to: losing a player makes everyone else drop them too.
        if (connected_client && all_peers_gone && active_connections_.count(key) && active_connections_[key].count(ev.peer))
          player_active_[active_connections_[key][ev.peer].player_idx].store(false, std::memory_order_release);
        if (connected_client && ev.data != 0) disconnect_reason_.store(ev.data, std::memory_order_release);
        host::log("slippi: disconnect (all peers gone: %d, connected client: %d)", all_peers_gone, connected_client);
        if (connected_client && all_peers_gone && AreAllConnectionsDisconnected()) do_loop_.store(false);
        break;
      }
      case ENET_EVENT_TYPE_CONNECT: {
        disable_packet_throttle_drops(ev.peer);
        int late_idx = 0;
        for (int i = 0; i < (int)server_.size(); ++i)
          if (server_[i]->address.host == ev.peer->address.host && server_[i]->address.port == ev.peer->address.port) { late_idx = i; break; }
        ActiveConnectionInfo info;
        info.player_idx = match_info_.remote[lobby_->RemoteOfConnection(late_idx)].player_idx;
        // A dropped player stays dropped: the other players have already moved on without them
        if (info.player_idx < PLAYER_COUNT_MAX && player_drop_times_ms_[info.player_idx] != 0) {
          info.is_disconnected = true;
          active_connections_[peer_key(ev.peer)][ev.peer] = info;
          enet_peer_disconnect(ev.peer, 0);
          break;
        }
        active_connections_[peer_key(ev.peer)][ev.peer] = info;
        player_active_[info.player_idx].store(true, std::memory_order_release);
        break;
      }
      default: break;
    }
  }
  Disconnect();
}

void NetplayClient::StartSlippiGame() {
  local_pad_queue_.clear();
  lobby_->ClearGuestPads();
  {
    std::lock_guard<std::mutex> lk(timing_mutex_);
    has_game_started_ = false;
    for (int i = 0; i < remote_player_count_; ++i) last_frame_timing_[i] = {0, time_us()};
    for (auto& a : remote_arrival_) a = {};
  }
  {
    std::lock_guard<std::mutex> lk(pad_mutex_);
    for (auto& b : early_pads_) b.clear();
  }
  {
    std::lock_guard<std::mutex> lk(ack_mutex_);
    for (int i = 0; i < remote_player_count_; ++i) { last_frame_acked_[i] = 0; ack_timers_[i].clear(); }
  }
  { std::lock_guard<std::mutex> lk(selection_mutex_); match_info_.Reset(); }
}

void NetplayClient::SendSlippiPad(std::unique_ptr<Pad> pad, const uint8_t* guest_wire) {
  ConnectStatus st = status_.load(std::memory_order_acquire);
  if (st == ConnectStatus::FAILED || st == ConnectStatus::DISCONNECTED) return;
  if (pad) {   // lobby
    lobby_->NoteLocalFrame(pad->frame);
    lobby_->QueueGuestPads(pad->frame, guest_wire);
  }
  if (pad) local_pad_queue_.push_front(std::move(pad));
  int min_ack = INT_MAX;
  {
    std::lock_guard<std::mutex> lk(ack_mutex_);
    for (int i = 0; i < remote_player_count_; ++i) {
      if (!lobby_->IsHead(i)) continue;   // a guest's frames are acknowledged by its PC
      if (!player_active_[match_info_.remote[i].player_idx].load(std::memory_order_acquire)) continue;
      min_ack = std::min(min_ack, last_frame_acked_[i]);
    }
  }
  if (!local_pad_queue_.empty()) min_ack = std::max(min_ack, local_pad_queue_.front()->frame - 128);
  while (!local_pad_queue_.empty() && local_pad_queue_.back()->frame < min_ack) local_pad_queue_.pop_back();
  lobby_->TrimGuestPads(min_ack);
  if (local_pad_queue_.empty()) return;
  int32_t frame = local_pad_queue_.front()->frame;
  auto spac = std::make_unique<Packet>();
  if (!lobby_->WritePads(*spac)) {   // lobby: a PC with guests sends its own message instead
    *spac << (uint8_t)NP_MSG_SLIPPI_PAD << lobby_->Wire(frame) << player_idx_ << local_pad_queue_.front()->checksum_frame << local_pad_queue_.front()->checksum;
    for (auto& p : local_pad_queue_) spac->append(p->buf, PAD_WIRE_SIZE);   // the inputs and the RNG bits
  }
  SendAsync(std::move(spac));
  uint64_t t = time_us();
  {
    std::lock_guard<std::mutex> lk(timing_mutex_);
    has_game_started_ = true;
    remote_game_started_.fill(true);
    for (int i = 0; i < remote_player_count_; ++i) last_frame_timing_[i] = {frame, t};
  }
  {
    std::lock_guard<std::mutex> lk(ack_mutex_);
    for (int i = 0; i < remote_player_count_; ++i) ack_timers_[i].push_back({frame, t});
  }
}

void NetplayClient::SendSlippiPadSuggestion(int32_t target_frame, uint32_t seq, const uint8_t* pad) {
  if (AllRemotesTakeEarlyPads()) { suggestions::note_not_needed(); return; }   // they get early pads, which say more
  auto spac = std::make_unique<Packet>();
  *spac << (uint8_t)NP_MSG_SLIPPI_PAD_SUGGESTION << player_idx_ << lobby_->Wire(target_frame) << seq;
  spac->append(pad, PAD_INPUT_SIZE);
  SendAsync(std::move(spac));
}

void NetplayClient::SetMatchSelections(PlayerSelections& s) {
  auto spac = std::make_unique<Packet>();
  {
    std::lock_guard<std::mutex> lk(selection_mutex_);
    match_info_.local.Merge(s);
    match_info_.local.player_idx = player_idx_;
    WriteSelections(*spac, match_info_.local);
  }
  SendAsync(std::move(spac));
  lobby_->ApplyGuestSelections();   // this PC's guests, with this PC's player (every round)
}

void NetplayClient::SendChatMessage(int message_id) {
  remote_sent_chat_message_id = (uint8_t)message_id;
  auto spac = std::make_unique<Packet>();
  *spac << (uint8_t)NP_MSG_SLIPPI_CHAT_MESSAGE << message_id << player_idx_;
  SendAsync(std::move(spac));
}
PlayerSelections NetplayClient::GetSlippiRemoteChatMessage(bool chat_enabled) {
  std::lock_guard<std::mutex> lk(chat_mutex_);
  PlayerSelections copied;
  if (remote_chat_message_selection_ && chat_enabled) {
    copied.message_id = remote_chat_message_selection_->message_id;
    copied.player_idx = remote_chat_message_selection_->player_idx;
    remote_chat_message_selection_->message_id = 0;
    remote_chat_message_selection_->player_idx = 0;
  } else {
    copied.message_id = 0; copied.player_idx = 0;
    if (remote_chat_message_selection_ && !chat_enabled && remote_chat_message_selection_->message_id > 0 &&
        remote_chat_message_selection_->message_id != CHAT_MSG_CHAT_DISABLED) {
      auto spac = std::make_unique<Packet>();
      *spac << (uint8_t)NP_MSG_SLIPPI_CHAT_MESSAGE << (int)CHAT_MSG_CHAT_DISABLED << player_idx_;
      SendAsync(std::move(spac));
      remote_sent_chat_message_id = 0;
      remote_chat_message_selection_ = nullptr;
    }
  }
  return copied;
}
uint8_t NetplayClient::GetSlippiRemoteSentChatMessage(bool chat_enabled) {
  if (!chat_enabled) return 0;
  uint8_t id = remote_sent_chat_message_id;
  remote_sent_chat_message_id = 0;
  return id;
}

std::unique_ptr<RemotePadOutput> NetplayClient::GetSlippiRemotePad(int index, int max_frame_count) {
  std::lock_guard<std::mutex> lk(pad_mutex_);
  auto out = std::make_unique<RemotePadOutput>();
  if (index >= 0 && index < REMOTE_PLAYER_MAX) {
    out->player_idx = (uint8_t)(index >= player_idx_ ? index + 1 : index);
    if (out->player_idx < PLAYER_COUNT_MAX) {
      out->is_disconnected = !player_active_[out->player_idx].load(std::memory_order_acquire);
      out->despawn_frame = despawn_frames_[out->player_idx].load(std::memory_order_acquire);
    }
  }
  if (index < 0 || index >= REMOTE_PLAYER_MAX || remote_pad_queue_[index].empty()) {
    Pad empty(0);
    out->latest_frame = 0;
    out->data.insert(out->data.end(), empty.buf, empty.buf + PAD_FULL_SIZE);
    return out;
  }
  out->latest_frame = 0;
  out->checksum_frame = remote_checksums_[index].frame;
  out->checksum = remote_checksums_[index].value;
  int count = 0;
  for (auto it = remote_pad_queue_[index].rbegin(); it != remote_pad_queue_[index].rend(); ++it) {
    out->latest_frame = std::max(out->latest_frame, (*it)->frame);
    out->data.insert(out->data.begin(), (*it)->buf, (*it)->buf + PAD_FULL_SIZE);
    if (++count >= max_frame_count) break;
  }
  return out;
}

void NetplayClient::DropOldRemoteInputs(int32_t finalized_frame) {
  std::lock_guard<std::mutex> lk(pad_mutex_);
  for (int i = 0; i < remote_player_count_; ++i)
    while (remote_pad_queue_[i].size() > 1 && remote_pad_queue_[i].back()->frame < finalized_frame) remote_pad_queue_[i].pop_back();
}
std::unordered_map<uint8_t, bool> NetplayClient::GetActivePlayerIndices() const {
  std::unordered_map<uint8_t, bool> r;
  for (uint8_t i = 0; i < PLAYER_COUNT_MAX; ++i) if (player_active_[i].load(std::memory_order_acquire)) r[i] = true;
  return r;
}
void NetplayClient::ForceDisconnectPlayer(uint8_t player_idx) {
  if (player_idx >= PLAYER_COUNT_MAX) return;
  player_active_[player_idx].store(false, std::memory_order_release);
  bool any = false;
  for (uint8_t i = 0; i < remote_player_count_; ++i)
    if (!lobby_->IsLocal(i) && player_active_[match_info_.remote[i].player_idx].load(std::memory_order_acquire)) any = true;
  if (!any && status_.load(std::memory_order_acquire) == ConnectStatus::CONNECTED) {
    host::log("slippi: all remote players force-disconnected");
    status_.store(ConnectStatus::DISCONNECTED, std::memory_order_release);
  }
  if (client_) wakeup_thread(client_);
}
void NetplayClient::ForceDisconnect(DisconnectReason reason) {
  pending_disconnect_reason_.store((uint32_t)reason, std::memory_order_release);
  disconnect_reason_.store((uint32_t)reason, std::memory_order_release);
  // Before the players are marked gone: this side is the one leaving, so the network thread must not
  // take it for those players dropping and report them to the others (ProcessPlayerDrops).
  status_.store(ConnectStatus::DISCONNECTED, std::memory_order_release);
  for (uint8_t i = 0; i < remote_player_count_; ++i) ForceDisconnectPlayer(match_info_.remote[i].player_idx);
}
// Adds an input from a remote player. pad_mutex_ held.
void NetplayClient::AddRemotePad(uint8_t pidx, int32_t frame, const uint8_t* data) {
  remote_pad_queue_[pidx].push_front(std::make_unique<Pad>(frame, data));
  remote_pad_history_[pidx].emplace_front(frame, data);
  if (remote_pad_history_[pidx].size() > (size_t)DROP_REPORT_INPUT_COUNT) remote_pad_history_[pidx].pop_back();
}

// Network thread. Finds the players just lost and tells the other players which inputs this side has
// for them. Those reports add to the player's inputs, so once they have had time to arrive the newest
// input is the one everyone should have; one later than that can leave players disagreeing, which the
// desync detection catches if it comes to matter. Returns whether reports are still awaited.
bool NetplayClient::ProcessPlayerDrops() {
  bool waiting = false;
  const uint64_t now = time_ms();
  lobby_->DropGuestsOfLostPcs();
  for (int i = 0; i < remote_player_count_; ++i) {
    const uint8_t port = match_info_.remote[i].player_idx;
    if (lobby_->IsLocal(i)) continue;
    if (port >= PLAYER_COUNT_MAX || player_active_[port].load(std::memory_order_acquire)) continue;
    // ForceDisconnect sets the status before marking the players, so when this side is the one leaving
    // this is already set: nobody else is affected and there is nothing to report.
    if (status_.load(std::memory_order_acquire) == ConnectStatus::DISCONNECTED) return false;
    int32_t last_frame;
    { std::lock_guard<std::mutex> lk(pad_mutex_); last_frame = remote_pad_history_[i].empty() ? 0 : remote_pad_history_[i].front().frame; }
    if (player_drop_times_ms_[port] == 0) {
      host::log("slippi: lost player %u, last input frame %d", port + 1, last_frame);
      player_drop_times_ms_[port] = now;
      SendPlayerDropReport(port);
    }
    if (despawn_frames_[port].load(std::memory_order_acquire) != 0) continue;
    if (now - player_drop_times_ms_[port] < (uint64_t)DROP_REPORT_WAIT_MS) { waiting = true; continue; }
    const int32_t despawn = lobby_->RoundDespawn(last_frame + DROP_DESPAWN_FRAMES);
    host::log("slippi: settled on player %u: last input frame %d, despawn frame %d", port + 1, last_frame, despawn);
    despawn_frames_[port].store(despawn, std::memory_order_release);
  }
  return waiting;
}

// Network thread.
void NetplayClient::SendPlayerDropReport(uint8_t port) {
  Packet spac;
  spac << (uint8_t)NP_MSG_SLIPPI_PLAYER_DROP << player_idx_ << port;
  {
    std::lock_guard<std::mutex> lk(pad_mutex_);
    const auto& history = remote_pad_history_[PlayerIdxFromPort(port)];
    spac << lobby_->Wire(history.empty() ? 0 : history.front().frame) << (uint8_t)history.size();
    for (const auto& pad : history) spac.append(pad.buf, PAD_WIRE_SIZE);
  }
  Send(spac);
}

// Network thread. Adds the inputs this side was missing from a report about a dropped player, most
// recent first. They are the real inputs, so they work as if the player had sent them; the game rolls
// back where they differ from its prediction.
void NetplayClient::AddPlayerDropReportInputs(uint8_t pidx, int32_t last_frame, uint8_t count, const uint8_t* inputs) {
  std::lock_guard<std::mutex> lk(pad_mutex_);
  const int32_t head = remote_pad_queue_[pidx].empty() ? 0 : remote_pad_queue_[pidx].front()->frame;
  const int64_t missing = (int64_t)last_frame - head;
  if (missing > 128) { host::log("slippi: player drop packet with too many frames (%lld)", (long long)missing); return; }
  for (int64_t i = missing - 1; i >= 0; --i) {
    uint8_t pad[PAD_WIRE_SIZE] = {};
    if (i < count) {
      std::memcpy(pad, inputs + i * PAD_WIRE_SIZE, PAD_WIRE_SIZE);
    } else {
      // DROP_REPORT_INPUT_COUNT should prevent this. The queue can't have gaps, so an input repeats; if
      // it differs from the real one the desync detection catches it.
      host::log("slippi: player drop packet is missing frame %lld", (long long)(last_frame - i));
      if (!remote_pad_queue_[pidx].empty()) std::memcpy(pad, remote_pad_queue_[pidx].front()->buf, PAD_WIRE_SIZE);
    }
    AddRemotePad(pidx, (int32_t)(last_frame - i), pad);
  }
}

// Once a dropped player's last input is settled it repeats. These go in the same queue as real inputs
// since they are just as final, so the game does not need to know the player is gone.
void NetplayClient::FillDroppedPlayerInputs(int32_t frame) {
  std::lock_guard<std::mutex> lk(pad_mutex_);
  for (int i = 0; i < remote_player_count_; ++i) {
    const uint8_t port = match_info_.remote[i].player_idx;
    if (port >= PLAYER_COUNT_MAX || despawn_frames_[port].load(std::memory_order_acquire) == 0) continue;
    auto& queue = remote_pad_queue_[i];
    if (queue.empty()) queue.push_front(std::make_unique<Pad>(0));
    while (queue.front()->frame < frame) queue.push_front(std::make_unique<Pad>(queue.front()->frame + 1, queue.front()->buf));
  }
}

bool NetplayClient::AreAllPeersDisconnectedForKey(const std::string& key) {
  if (!active_connections_.count(key)) return true;
  for (auto& p : active_connections_[key]) if (!p.second.is_disconnected) return false;
  return true;
}
bool NetplayClient::AreAllConnectionsDisconnected() {
  for (auto& c : active_connections_) for (auto& p : c.second) if (!p.second.is_disconnected) return false;
  return true;
}
// Melee Unlocked's build message, as its builds read it (1.0.95): version 1, this side's port, the
// retail game (no mod view, no fingerprint, no name), then the capabilities byte: early pads taken
// (Native only: the Recomp's game code predicts the Slippi way), pre-match pings answered, and the
// Static engine bit on the Recomp. Nothing after it: Melee Unlocked reads the absent bytes as none.
void NetplayClient::SendBuild() {
  if (std::getenv("MELEE_TEST_NO_BUILD_MESSAGE")) { host::log("slippi: build message suppressed (test)"); return; }
  const bool early = online::early_inputs_accept();
  const uint8_t caps = (uint8_t)((early ? 1 : 0) | 2 | (host::game_image ? 0 : 4));
  Packet p;
  p << (uint8_t)NP_MSG_MU_BUILD << (uint8_t)'M' << (uint8_t)'U' << (uint8_t)'B' << (uint8_t)1 << player_idx_
    << (uint8_t)0 << (uint8_t)0 << (uint8_t)0 << caps;
  Send(p);   // network thread
  host::log("slippi: sending build: retail game, %s", early ? "takes early inputs" : host::game_image ? "early inputs off" : "Static engine");
}

void NetplayClient::RemoteBuildPings(int index, bool* received, bool* pings) {
  std::lock_guard<std::mutex> lk(build_mutex_);
  const bool ok = index >= 0 && index < REMOTE_PLAYER_MAX;
  *received = ok && remote_build_[index].received;
  *pings = ok && remote_build_[index].pings;
}

// A pre-match ping to every opponent that answers them, until in-match pings take over (pad acks).
void NetplayClient::SendPrematchPing() {
  if (last_ping_ms_.load(std::memory_order_relaxed) > 0) return;
  bool anyone = false;
  {
    std::lock_guard<std::mutex> lk(build_mutex_);
    for (int i = 0; i < remote_player_count_; ++i) if (remote_build_[i].pings) anyone = true;
  }
  if (!anyone) return;
  Packet p;
  p << (uint8_t)NP_MSG_MU_PING << (uint8_t)'M' << (uint8_t)'U' << (uint8_t)'P' << (uint8_t)1 << (uint8_t)0 << player_idx_ << (uint32_t)time_us();
  Send(p);
}

bool NetplayClient::AllRemotesTakeEarlyPads() {
  std::lock_guard<std::mutex> lk(build_mutex_);
  if (remote_player_count_ == 0) return false;
  for (int i = 0; i < remote_player_count_; ++i) if (lobby_->IsHead(i) && !remote_build_[i].early_pads) return false;
  return true;
}

void NetplayClient::SendEarlyPad(int32_t target, const uint8_t pad[host::early_input::kPadBytes]) {
  if (status_.load(std::memory_order_acquire) != ConnectStatus::CONNECTED) return;
  bool anyone = false;
  {
    std::lock_guard<std::mutex> lk(build_mutex_);
    for (int i = 0; i < remote_player_count_; ++i) if (remote_build_[i].early_pads) anyone = true;
  }
  if (!anyone) return;   // nobody on the other side takes them: no message at all
  if (relayed_.load(std::memory_order_acquire)) return;   // the relay carries a frame's pads and little more
  host::early_input::note_packet();
  auto p = std::make_unique<Packet>();
  *p << (uint8_t)NP_MSG_MU_EARLY_PAD << (uint8_t)'M' << (uint8_t)'U' << (uint8_t)'E' << (uint8_t)1 << player_idx_ << lobby_->Wire(target);
  for (int i = 0; i < host::early_input::kPadBytes; ++i) *p << pad[i];
  // A lobby match (every player on this build): numbered, as Slippi numbers its input suggestions. Other builds read
  // the message up to the pad and are sent exactly that.
  if (keep_trying_) *p << (uint32_t)(early_seq_.fetch_add(1, std::memory_order_relaxed) + 1);
  SendAsync(std::move(p));
}

void NetplayClient::EarlyPads(int index, int32_t latest, std::vector<host::early_input::Entry>& out) {
  out.clear();
  if (index < 0 || index >= remote_player_count_) return;
  std::lock_guard<std::mutex> lk(pad_mutex_);
  early_pads_[index].drop_through(latest);
  out = early_pads_[index].entries();
}

bool NetplayClient::RemotePadEarlyMs(int32_t frame, double* early_ms) {
  const uint64_t now = time_us();
  bool any = false;
  double least = 0.0;
  std::lock_guard<std::mutex> lk(timing_mutex_);
  for (int i = 0; i < remote_player_count_; ++i) {
    if (!lobby_->IsHead(i) || !player_active_[match_info_.remote[i].player_idx].load(std::memory_order_acquire)) continue;
    const FrameTiming a = remote_arrival_[i];
    if (a.frame <= 0) return false;
    const double early = (double)((int64_t)now - (int64_t)a.time_us) / 1000.0 + ((double)a.frame - (double)frame) * 16.683;
    if (!any || early < least) least = early;
    any = true;
  }
  if (any) *early_ms = least;
  return any;
}

double NetplayClient::GetAndResetAvgPingMs() {
  uint64_t sum = ping_sample_sum_us_.exchange(0, std::memory_order_relaxed);
  uint64_t count = ping_sample_count_.exchange(0, std::memory_order_relaxed);
  return count ? (double)sum / (double)count / 1000.0 : 0.0;
}
int32_t NetplayClient::CalcTimeOffsetUs() {
  std::vector<int> offsets;
  for (int i = 0; i < remote_player_count_; ++i) {
    if (!lobby_->IsHead(i) || !player_active_[match_info_.remote[i].player_idx].load(std::memory_order_acquire)) continue;
    std::vector<int32_t> buf;
    { std::lock_guard<std::mutex> lk(timing_mutex_); buf = frame_offset_data_[i].buf; }
    if (buf.empty()) continue;
    std::sort(buf.begin(), buf.end());
    int n = (int)buf.size(), off = (int)((1.0f / 3.0f) * n), end = n - off;
    int sum = 0;
    for (int k = off; k < end; ++k) sum += buf[k];
    int count = end - off;
    if (count <= 0) return 0;
    offsets.push_back(sum / count);
  }
  if (offsets.empty()) return 0;
  return *std::min_element(offsets.begin(), offsets.end());
}
void NetplayClient::ResetTimeOffsets() {
  std::lock_guard<std::mutex> lk(timing_mutex_);
  for (auto& fod : frame_offset_data_) { fod.buf.clear(); fod.idx = 0; }
}
int NetplayClient::TimeOffsetSamples() {
  int fewest = -1;
  for (int i = 0; i < remote_player_count_; ++i) {
    if (!lobby_->IsHead(i) || !player_active_[match_info_.remote[i].player_idx].load(std::memory_order_acquire)) continue;
    std::lock_guard<std::mutex> lk(timing_mutex_);
    const int n = (int)frame_offset_data_[i].buf.size();
    if (fewest < 0 || n < fewest) fewest = n;
  }
  return fewest < 0 ? 0 : fewest;
}

// ---------------------------------------------------------------- matchmaking
Matchmaking::LocalPeer Matchmaking::local_peer;
uint16_t Matchmaking::forced_port = 0;
bool Matchmaking::server_allowed = true;

Matchmaking::Matchmaking(User* user) : user_(user) {}
Matchmaking::~Matchmaking() {
  is_mm_terminated_ = true;
  fail("Matchmaking shut down");
  if (thread_.joinable()) thread_.join();
  terminateMmConnection();
}
// The text is stored before the state that announces it, so a reader that sees the error state
// always finds its text.
void Matchmaking::fail(const std::string& message) {
  { std::lock_guard<std::mutex> lk(result_mutex_); error_msg_ = message; }
  state_ = ERROR_ENCOUNTERED;
}
void Matchmaking::FindMatch(MatchSearchSettings settings) {
  is_mm_connected_ = false;
  search_settings_ = settings;
  { std::lock_guard<std::mutex> lk(result_mutex_); error_msg_.clear(); }
  const bool given = !settings.ticket.empty();   // arranged elsewhere: no server, no version gate
  if (!given && !local_peer.enabled && !server_allowed) {
    fail("Matchmaking is off in automated runs");
    host::log("slippi: matchmaking blocked: hidden or scripted run without --allow-matchmaking");
    return;
  }
  // Version gate (slippi_version.h): Slippi's servers have named a newer version than the one this
  // build speaks, so it stays out of every online mode until it is updated. Local test peering has
  // no server and is not gated.
  const std::string latest = given || local_peer.enabled || !user_ ? std::string() : user_->GetUserInfo().latest_version;
  if (version_newer(latest, SLIPPI_SEMVER)) {
    fail("Slippi " + latest + " is out. This build needs an update");
    host::log("slippi: matchmaking blocked: Slippi is on %s and this build speaks %s", latest.c_str(), SLIPPI_SEMVER);
    return;
  }
  state_ = INITIALIZING;
  host::log("slippi: matchmaking started (mode %d, code '%s')", settings.mode, settings.connect_code.c_str());
  thread_ = std::thread(&Matchmaking::MatchmakeThread, this);
}
void Matchmaking::MatchmakeThread() {
  // Nothing may leave this thread as an exception (that would end the process): whatever a step
  // throws on unexpected server data becomes a failed search.
  try {
    while (IsSearching()) {
      if (is_mm_terminated_) break;
      switch (state_.load()) {
        case INITIALIZING: startMatchmaking(); break;
        case MATCHMAKING: handleMatchmaking(); break;
        case OPPONENT_CONNECTING: handleConnecting(); break;
        default: break;
      }
    }
  } catch (const std::exception& e) {
    host::log("slippi: matchmaking stopped on an error: %s", e.what());
    fail("Matchmaking failed on an unexpected response");
  } catch (...) {
    host::log("slippi: matchmaking stopped on an unknown error");
    fail("Matchmaking failed on an unexpected response");
  }
  terminateMmConnection();
}
void Matchmaking::disconnectFromServer() {
  is_mm_connected_ = false;
  if (!server_) return;
  enet_peer_disconnect(server_, 0);
  ENetEvent ev;
  while (enet_host_service(client_, &ev, 3000) > 0) {
    if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
    else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) { server_ = nullptr; return; }
  }
  enet_peer_reset(server_);
  server_ = nullptr;
}
void Matchmaking::terminateMmConnection() {
  session_.reset();   // leaves the queue if still in it, without waiting on the network
  disconnectFromServer();
  if (client_) { enet_host_destroy(client_); client_ = nullptr; }
}

static std::string local_address_string(ENetAddress* mm_address) {
  ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
  if (s == ENET_SOCKET_NULL) return "";
  ENetAddress a;
  std::string out;
  if (enet_socket_connect(s, mm_address) != -1 && enet_socket_get_address(s, &a) != -1) {
    struct in_addr in; in.s_addr = a.host;
    char buf[32]; inet_ntop(AF_INET, &in, buf, sizeof buf);
    out = buf;
  }
  enet_socket_destroy(s);
  return out;
}

static int mm_send(ENetPeer* server, const json& msg) {
  std::string s = msg.dump();
  ENetPacket* p = enet_packet_create(s.c_str(), s.size(), ENET_PACKET_FLAG_RELIABLE);
  return enet_peer_send(server, 0, p);
}
static int mm_receive(ENetHost* client, json& msg, int timeout_ms) {
  const int step = 250;
  int attempts = std::max(timeout_ms, step) / step;
  for (int i = 0; i < attempts; ++i) {
    ENetEvent ev;
    int net = enet_host_service(client, &ev, step);
    if (net <= 0) continue;
    if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
      std::string s((const char*)ev.packet->data, ev.packet->dataLength);
      enet_packet_destroy(ev.packet);
      try { msg = json::parse(s); } catch (const std::exception& e) { host::log("slippi: bad matchmaking JSON"); return -3; }
      return 0;
    }
    if (ev.type == ENET_EVENT_TYPE_DISCONNECT) return -2;
  }
  return -1;
}

struct Matchmaking::Ticket { const json& resp; };

// Local test peering: the get-ticket-resp Slippi's matchmaking server would send this instance.
// Players are listed by port (1-based), the local one flagged isLocalPlayer; everyone is on
// 127.0.0.1 so ipAddress and ipAddressLan are the same. Player 1 (index 0) is the decider. A
// two-player match keeps the six-stage list the local harness always used; with more players
// "stages" is left out, so the parser's default for more than two players applies (no Fountain
// of Dreams).
static json local_peer_ticket(const UserInfo& me, Matchmaking::OnlinePlayMode mode) {
  using MM = Matchmaking;
  const auto& local_peer = MM::local_peer;
  const int n = (int)local_peer.remotes.size() + 1;
  json players = json::array();
  for (int i = 0, r = 0; i < n; ++i) {
    json p;
    const bool local = i == local_peer.local_index;
    std::string addr = local ? "127.0.0.1:" + std::to_string(local_peer.local_port)
                             : r < (int)local_peer.remotes.size() ? local_peer.remotes[r++] : std::string();
    if (local) {
      p["uid"] = me.uid; p["displayName"] = me.display_name; p["connectCode"] = me.connect_code;
    } else if (n == 2) {
      p["uid"] = "local-peer"; p["displayName"] = "Peer"; p["connectCode"] = "PEER#001";
    } else {
      p["uid"] = "local-peer-" + std::to_string(i + 1); p["displayName"] = "Peer " + std::to_string(i + 1);
      p["connectCode"] = "PEER#00" + std::to_string(i + 1);
    }
    p["port"] = i + 1;
    p["isLocalPlayer"] = local;
    p["ipAddress"] = addr;
    p["ipAddressLan"] = addr;
    players.push_back(p);
  }
  const char* mode_name = mode == MM::DIRECT ? "direct" : mode == MM::TEAMS ? "teams" : mode == MM::PARTY ? "party" : "unranked";
  json resp;
  resp["type"] = "get-ticket-resp";
  resp["matchId"] = "mode." + std::string(mode_name) + "-local-test";
  resp["players"] = players;
  resp["isHost"] = local_peer.local_index == 0;
  if (n == 2) resp["stages"] = {0x2, 0x3, 0x8, 0x1C, 0x1F, 0x20};
  return resp;
}

void Matchmaking::startMatchmaking() {
  if (!search_settings_.ticket.empty()) {
    // A match arranged elsewhere (MatchSearchSettings::ticket): its ticket, read like the server's.
    client_ = nullptr;
    host_port_ = search_settings_.ticket_port;
    json resp = json::parse(search_settings_.ticket, nullptr, false);
    if (resp.is_discarded()) { fail("The lobby's match details could not be read"); return; }
    if (!ingest_ticket(Ticket{resp})) return;
    state_ = OPPONENT_CONNECTING;
    host::log("slippi: lobby match %s: player %d of %zu, connecting on port %d", mm_result_.id.c_str(), local_player_index_ + 1,
              player_info_.size(), host_port_);
    return;
  }
  if (!local_peer.enabled) {
    std::string error;
    if (!user_ || !user_->CheckSessionCompatibility(&error)) {
      fail(error.empty() ? "Could not check Slippi version. Try again." : error);
      return;
    }
    if (is_mm_terminated_ || state_ != INITIALIZING) return;
  }
  client_ = nullptr;
  UserInfo me = user_->GetUserInfo();
  static std::mt19937 rng((uint32_t)time_ms());

  if (local_peer.enabled) {
    // 2-4 local instances peer directly. The match is the get-ticket-resp the server would send,
    // run through the same parser as a real one (player list, local index, decider, addresses).
    host_port_ = local_peer.local_port;
    json resp = local_peer_ticket(me, search_settings_.mode);
    if (!ingest_ticket(Ticket{resp})) return;
    state_ = OPPONENT_CONNECTING;
    host::log("slippi: local peer test: %s, player %d of %zu (decider %d)", mm_result_.id.c_str(),
              local_player_index_, player_info_.size(), is_host_);
    return;
  }

  if (mm_test_server(nullptr, nullptr)) { startLegacyMatchmaking(me); return; }

  // The host is bound to the port the match will be played on. Talking to the STUN servers through its
  // socket creates the NAT mapping the other players will use and says what it is.
  for (int retry = 0; !client_ && retry < 15; ++retry) {
    host_port_ = forced_port ? forced_port : 41000 + (int)(rng() % 10000);
    ENetAddress addr; addr.host = ENET_HOST_ANY; addr.port = (enet_uint16)host_port_;
    client_ = enet_host_create(&addr, 1, 3, 0, 0);
  }
  if (!client_) { fail("Failed to create mm client"); return; }
  host::log("slippi: matchmaking on local port %d", host_port_);

  static const std::pair<const char*, uint16_t> stun_servers[] = {
      {"stun.l.google.com", 19302}, {"stun1.l.google.com", 19302}, {"stun.cloudflare.com", 3478}, {"global.stun.twilio.com", 3478}};
  std::vector<ENetAddress> stun_addrs;
  for (const auto& s : stun_servers) {
    ENetAddress a;
    if (enet_address_set_host(&a, s.first) != 0) { host::log("slippi: cannot resolve STUN server %s", s.first); continue; }
    a.port = s.second;
    stun_addrs.push_back(a);
  }
  has_stun_addr_ = !stun_addrs.empty();
  if (has_stun_addr_) { stun_ip_ = stun_addrs[0].host; stun_port_ = stun_addrs[0].port; }

  // The LAN address the other player can use when both are behind the same public address.
  std::string lan_addr;
  if (has_stun_addr_) {
    ENetAddress a; a.host = stun_ip_; a.port = stun_port_;
    std::string lan = local_address_string(&a);
    if (!lan.empty()) lan_addr = lan + ":" + std::to_string(host_port_);
  }

  // Two servers asked in order, so a network that blocks the first ones still gets answers; the two
  // answers classify the NAT. The public address itself never goes in the log.
  mmws::StunAddress stun[2];
  for (const auto& a : stun_addrs) {
    if (is_mm_terminated_) return;
    if (!stun[0].answered) {
      if (stunBindingRequest(a.host, a.port, stun[0])) { stun_ip_ = a.host; stun_port_ = a.port; }   // keepalives go to one that answers
    } else if (stunBindingRequest(a.host, a.port, stun[1])) {
      break;
    }
  }
  last_keepalive_ms_ = time_ms();
  const int answers = (int)stun[0].answered + (int)stun[1].answered;
  if (answers == 0) host::log("slippi: STUN lookup failed, the matchmaking service will use the address it sees");
  else host::log("slippi: STUN servers answered: %d of 2, NAT type %s", answers, mmws::classify_nat(stun[0], stun[1]));

  json join;
  join["type"] = "join";
  join["user"] = {{"uid", me.uid}, {"playKey", me.play_key}, {"connectCode", me.connect_code}, {"displayName", me.display_name}};
  join["search"] = {{"mode", (int)search_settings_.mode},
                    {"connectCode", std::vector<uint8_t>(search_settings_.connect_code.begin(), search_settings_.connect_code.end())}};
  join["appVersion"] = SLIPPI_SEMVER;
  // The port the other players should send to: the STUN-mapped one when known.
  int port = host_port_;
  json candidates = json::array();
  const mmws::StunAddress& reflexive = stun[0].answered ? stun[0] : stun[1];
  if (reflexive.answered) {
    candidates.push_back({{"ip", mmws::ip_string(reflexive.ip)}, {"port", reflexive.port}, {"type", "srflx"}});
    port = reflexive.port;
  }
  if (const size_t colon = lan_addr.rfind(':'); colon != std::string::npos)
    candidates.push_back({{"ip", lan_addr.substr(0, colon)}, {"port", std::atoi(lan_addr.c_str() + colon + 1)}, {"type", "host"}});
  join["port"] = port;
  join["ipAddressLan"] = lan_addr;
  if (!candidates.empty()) join["candidates"] = candidates;
  join["natType"] = mmws::classify_nat(stun[0], stun[1]);

  // A cancel that arrived during STUN must not start a session nobody will poll.
  if (is_mm_terminated_) return;
  session_ = std::make_unique<mmws::Session>(mmws::service_url(SLIPPI_SEMVER), join.dump(-1, ' ', false, json::error_handler_t::replace));
  state_ = MATCHMAKING;
  host::log("slippi: matchmaking search started");
}

// The ENet matchmaking protocol Slippi used before 3.7.0, kept for the test stand-in only.
void Matchmaking::startLegacyMatchmaking(const UserInfo& me) {
  static std::mt19937 rng((uint32_t)time_ms());
  for (int retry = 0; !client_ && retry < 15; ++retry) {
    host_port_ = forced_port ? forced_port : 41000 + (int)(rng() % 10000);
    ENetAddress addr; addr.host = ENET_HOST_ANY; addr.port = (enet_uint16)host_port_;
    client_ = enet_host_create(&addr, 1, 3, 0, 0);
  }
  if (!client_) { fail("Failed to create mm client"); return; }
  ENetAddress addr;
  std::string test_host;
  int test_port = 0;
  if (mm_test_server(&test_host, &test_port)) {
    enet_address_set_host(&addr, test_host.c_str());
    addr.port = (enet_uint16)test_port;
    host::log("slippi: matchmaking stand-in at %s:%d (test)", test_host.c_str(), test_port);
  } else {
    enet_address_set_host(&addr, "mm.slippi.gg");
    addr.port = 43113;
  }
  server_ = enet_host_connect(client_, &addr, 3, 0);
  if (!server_) { fail("Failed to start connection to mm server"); return; }
  int attempts = 0;
  while (!is_mm_connected_) {
    ENetEvent ev;
    int net = enet_host_service(client_, &ev, 500);
    if (net <= 0 || ev.type != ENET_EVENT_TYPE_CONNECT) {
      if (++attempts >= 20) { fail("Failed to connect to mm server"); host::log("slippi: cannot reach mm.slippi.gg"); return; }
      continue;
    }
    client_->intercept = intercept_callback;
    is_mm_connected_ = true;
    host::log("slippi: connected to matchmaking server");
  }
  std::string lan = local_address_string(&addr);
  std::string lan_addr = lan.empty() ? "" : lan + ":" + std::to_string(host_port_);
  std::vector<uint8_t> code_buf(search_settings_.connect_code.begin(), search_settings_.connect_code.end());
  json req;
  req["type"] = "create-ticket";
  req["user"] = {{"uid", me.uid}, {"playKey", me.play_key}, {"connectCode", me.connect_code}, {"displayName", me.display_name}};
  req["search"] = {{"mode", (int)search_settings_.mode}, {"connectCode", code_buf}};
  req["appVersion"] = SLIPPI_SEMVER;
  req["ipAddressLan"] = lan_addr;
  mm_send(server_, req);
  json resp;
  if (mm_receive(client_, resp, 5000) != 0) { fail("Failed to join mm queue"); return; }
  if (str_or(resp, "type", "") != "create-ticket-resp") {
    fail("Invalid response when joining mm queue");
    host::log("slippi: mm response: %s", resp.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
    return;
  }
  std::string err = str_or(resp, "error", "");
  if (!err.empty()) { fail(err); host::log("slippi: mm error: %s", err.c_str()); return; }
  state_ = MATCHMAKING;
  host::log("slippi: matchmaking ticket created");
}

// Sends a STUN binding request from the netplay socket and reads back the public address the server
// saw it come from: 3 tries of half a second each.
bool Matchmaking::stunBindingRequest(uint32_t ip, uint16_t port, mmws::StunAddress& out) {
  uint8_t request[mmws::STUN_REQUEST_LEN];
  mmws::stun_build_request(request);
  ENetAddress server; server.host = ip; server.port = port;
  ENetBuffer send_buf; send_buf.data = request; send_buf.dataLength = sizeof request;
  for (int attempt = 0; attempt < 3; ++attempt) {
    if (enet_socket_send(client_->socket, &server, &send_buf, 1) != (int)sizeof request) { host::log("slippi: STUN send failed"); return false; }
    const uint64_t start = time_ms();
    while (time_ms() - start < 500) {
      if (is_mm_terminated_) return false;
      enet_uint32 condition = ENET_SOCKET_WAIT_RECEIVE;
      if (enet_socket_wait(client_->socket, &condition, 100) != 0) { host::log("slippi: STUN wait failed"); return false; }
      if (!(condition & ENET_SOCKET_WAIT_RECEIVE)) continue;
      uint8_t response[512];
      ENetBuffer recv_buf; recv_buf.data = response; recv_buf.dataLength = sizeof response;
      ENetAddress from;
      const int got = enet_socket_receive(client_->socket, &from, &recv_buf, 1);
      if (got <= 0) continue;
      if (mmws::stun_parse_response(request, response, (size_t)got, out)) return true;
    }
  }
  return false;
}

// Keeps the netplay socket's NAT mapping alive while queued. The reply is drained so the netplay
// host does not find it later.
void Matchmaking::sendStunKeepalive() {
  last_keepalive_ms_ = time_ms();
  if (!client_ || !has_stun_addr_) return;
  uint8_t request[mmws::STUN_REQUEST_LEN];
  mmws::stun_build_request(request);
  ENetAddress server; server.host = stun_ip_; server.port = stun_port_;
  ENetBuffer send_buf; send_buf.data = request; send_buf.dataLength = sizeof request;
  enet_socket_send(client_->socket, &server, &send_buf, 1);
  enet_uint32 condition = ENET_SOCKET_WAIT_RECEIVE;
  if (enet_socket_wait(client_->socket, &condition, 100) == 0 && (condition & ENET_SOCKET_WAIT_RECEIVE)) {
    uint8_t response[512];
    ENetBuffer recv_buf; recv_buf.data = response; recv_buf.dataLength = sizeof response;
    ENetAddress from;
    enet_socket_receive(client_->socket, &from, &recv_buf, 1);
  }
}

void Matchmaking::handleMatchmaking() {
  if (state_ != MATCHMAKING) return;
  if (!session_) { handleLegacyMatchmaking(); return; }
  switch (session_->state()) {
    case mmws::Session::CONNECTING:
    case mmws::Session::QUEUED:
      if (has_stun_addr_ && time_ms() - last_keepalive_ms_ >= 15000) sendStunKeepalive();
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
      return;
    case mmws::Session::FAILED: {
      std::string message = session_->error_message();
      const std::string latest = session_->latest_version();
      session_.reset();
      if (!latest.empty() && user_) user_->OverwriteLatestVersion(latest);   // for players whose update check is broken
      fail(message.empty() ? "Matchmaking failed" : message);
      return;
    }
    case mmws::Session::MATCHED: break;
    default:
      session_.reset();
      fail("Matchmaking was cancelled");
      return;
  }
  const std::string text = session_->take_result_json();
  session_.reset();
  json resp = json::parse(text, nullptr, false);
  if (text.empty() || resp.is_discarded() || !resp.is_object()) { fail("Invalid response when getting mm status"); return; }
  if (!ingest_ticket(Ticket{resp})) return;
  terminateMmConnection();   // frees the port for the netplay client
  state_ = OPPONENT_CONNECTING;
  host::log("slippi: opponent found (decider: %d)", is_host_);
}

void Matchmaking::handleLegacyMatchmaking() {
  json resp;
  int r = mm_receive(client_, resp, 2000);
  if (r == -1) return;
  if (r != 0) { fail("Lost connection to the mm server"); return; }
  if (str_or(resp, "type", "") != "get-ticket-resp") { fail("Invalid response when getting mm status"); return; }
  std::string err = str_or(resp, "error", "");
  std::string latest = str_or(resp, "latestVersion", "");
  if (!err.empty()) {
    if (!latest.empty()) user_->OverwriteLatestVersion(latest);
    fail(err);
    host::log("slippi: mm error: %s", err.c_str());
    return;
  }
  if (!ingest_ticket(Ticket{resp})) return;
  terminateMmConnection();
  state_ = OPPONENT_CONNECTING;
  host::log("slippi: opponent found (decider: %d)", is_host_);
}

// The part of a get-ticket-resp that describes the match: players, local index, the address to
// reach each remote (LAN when on the same external IP), decider, stages and items. Everything is
// read type-checked and the player list is checked against the fixed per-player arrays (see
// ParsedTicket); a ticket that fails is refused whole.
static Matchmaking::ParsedTicket parse_ticket(const json& resp) {
  Matchmaking::ParsedTicket t;
  t.match_id = str_or(resp, "matchId", "");
  const json* queue = json_member(resp, "players");
  if (!queue || !queue->is_array()) { t.error = "no player list"; return t; }
  if (queue->size() < 2 || queue->size() > (size_t)PLAYER_COUNT_MAX) { t.error = std::to_string(queue->size()) + " players"; return t; }
  std::string local_external_ip;
  bool have_local = false, port_used[PLAYER_COUNT_MAX] = {};
  for (const auto& el : *queue) {
    if (!el.is_object()) { t.error = "a player entry is not an object"; return t; }
    UserInfo p;
    bool is_local = bool_or(el, "isLocalPlayer", false);
    p.uid = str_or(el, "uid", "");
    p.display_name = str_or(el, "displayName", "");
    p.connect_code = str_or(el, "connectCode", "");
    p.port = int_or(el, "port", 0);
    p.is_bot = bool_or(el, "isBot", false);
    if (const json* rank = json_member(el, "rank"); rank && rank->is_object()) {
      auto num = [&](const char* k) { const json* v = json_member(*rank, k); return v && v->is_number() ? v->get<double>() : 0.0; };
      p.ranked_rating = (float)num("rating");
      p.ranked_update_count = (uint32_t)std::max(0.0, num("updateCount"));
      p.ranked_global_placement = (uint16_t)std::clamp(num("globalPlacement"), 0.0, 65535.0);
      p.ranked_regional_placement = (uint16_t)std::clamp(num("regionalPlacement"), 0.0, 65535.0);
      p.ranked_mmr = (float)num("mmr");
    }
    if (p.port < 1 || p.port > PLAYER_COUNT_MAX) { t.error = "player port " + std::to_string(p.port); return t; }
    // A lobby match's guest: it plays on the PC of the player on port partnerOf (our lobby's tickets only).
    if (const int partner = int_or(el, "partnerOf", 0); partner != 0) {
      if (partner < 1 || partner > PLAYER_COUNT_MAX || partner == p.port) { t.error = "partnerOf " + std::to_string(partner); return t; }
      if (t.partner_of.empty()) t.partner_of.assign(PLAYER_COUNT_MAX, -1);
      t.partner_of[(size_t)p.port - 1] = (int8_t)(partner - 1);
      if (is_local) { t.error = "the local player is another's partner"; return t; }
    }
    if (port_used[p.port - 1]) { t.error = "port " + std::to_string(p.port) + " used twice"; return t; }
    port_used[p.port - 1] = true;
    if (const json* cm = json_member(el, "chatMessages"))
      if (cm->is_array()) for (const auto& m : *cm) if (m.is_string()) p.chat_messages.push_back(m.get<std::string>());
    if (p.chat_messages.size() != 16) p.chat_messages = User::GetDefaultChatMessages();
    t.players.push_back(p);
    if (is_local) {
      std::string ip = str_or(el, "ipAddress", "1.1.1.1:123");
      local_external_ip = ip.substr(0, ip.find(':'));
      t.local_player_index = p.port - 1;
      have_local = true;
    }
  }
  if (!have_local) { t.error = "no local player"; return t; }
  t.remote_count = (int)t.players.size() - 1;
  if (!t.partner_of.empty()) {
    // Each partner's PC is a player of the ticket that is no partner itself.
    for (int port = 0; port < PLAYER_COUNT_MAX; ++port) {
      const int head = t.partner_of[(size_t)port];
      if (head < 0) continue;
      if (!port_used[head] || t.partner_of[(size_t)head] >= 0) { t.error = "partnerOf names no PC's player"; return t; }
    }
  }
  for (const auto& el : *queue) {
    if (int_or(el, "port", 0) - 1 == t.local_player_index) continue;
    if (int_or(el, "partnerOf", 0) != 0) continue;   // a guest: reached through its PC's first player
    std::string ext = str_or(el, "ipAddress", "1.1.1.1:123");
    std::string lan = str_or(el, "ipAddressLan", "1.1.1.1:123");
    if (ext.substr(0, ext.find(':')) != local_external_ip || lan.empty()) t.remote_ips.push_back(ext);
    else t.remote_ips.push_back(lan);
  }
  t.is_host = bool_or(resp, "isHost", false);
  if (const json* stages = json_member(resp, "stages"))
    if (stages->is_array()) for (const auto& s : *stages) if (s.is_number()) t.stages.push_back((uint16_t)s.get<int>());
  if (t.stages.empty()) {
    t.stages = {0x3, 0x8, 0x1C, 0x1F, 0x20};
    if (t.players.size() == 2) t.stages.push_back(0x2);
  }
  t.items = uint_or(resp, "items", 0u);
  t.ok = true;
  return t;
}

Matchmaking::ParsedTicket Matchmaking::ParseTicket(const std::string& json_text) {
  ParsedTicket t;
  try {
    json resp = json::parse(json_text, nullptr, false);
    if (resp.is_discarded()) { t.error = "not JSON"; return t; }
    return parse_ticket(resp);
  } catch (const std::exception& e) {
    t = ParsedTicket();
    t.error = e.what();
  }
  return t;
}

bool Matchmaking::ingest_ticket(const Ticket& ticket) {
  ParsedTicket t = parse_ticket(ticket.resp);
  host::log("slippi: match id %s", t.match_id.c_str());
  remote_ips_.clear();
  MatchmakeResult result;
  if (t.ok) { result.id = t.match_id; result.players = t.players; result.stages = t.stages; result.items = t.items; }
  // The result is swapped in complete. A netplay client left from an earlier attempt is destroyed
  // after the lock is released (its destructor waits on its thread).
  std::unique_ptr<NetplayClient> old_client;
  {
    std::lock_guard<std::mutex> lk(result_mutex_);
    old_client = std::move(netplay_client_);
    if (!t.ok) {
      player_info_.clear();
    } else {
      player_info_.swap(t.players);
      local_player_index_ = t.local_player_index;
      allowed_stages_.swap(t.stages);
      mm_result_ = std::move(result);
    }
  }
  old_client.reset();
  if (!t.ok) {
    host::log("slippi: matchmaking ticket refused: %s", t.error.c_str());
    fail("Invalid match details from the mm server");
    return false;
  }
  remote_ips_.swap(t.remote_ips);
  partner_of_.swap(t.partner_of);
  remote_count_ = t.remote_count;
  is_host_ = t.is_host;
  return true;
}


void Matchmaking::handleConnecting() {
  const bool given = !search_settings_.ticket.empty();
  if (!local_peer.enabled && !given) {
    std::string error;
    if (!user_ || !user_->CheckSessionCompatibility(&error)) {
      fail(error.empty() ? "Could not check Slippi version. Try again." : error);
      return;
    }
    if (is_mm_terminated_ || state_ != OPPONENT_CONNECTING) return;
  }
  {
    std::unique_ptr<NetplayClient> old_client;
    { std::lock_guard<std::mutex> lk(result_mutex_); old_client = std::move(netplay_client_); }
  }
  std::vector<std::string> addrs;
  std::vector<uint16_t> ports;
  for (auto& ip : remote_ips_) {
    size_t colon = ip.find(':');
    addrs.push_back(ip.substr(0, colon));
    ports.push_back((uint16_t)std::atoi(ip.substr(colon + 1).c_str()));
  }
  const size_t remotes = partner_of_.empty() ? remote_ips_.size() : (size_t)std::max(0, remote_count_);
  const uint8_t remote_count = (uint8_t)std::min<size_t>(remotes, (size_t)REMOTE_PLAYER_MAX);
  // (a lobby match keeps trying until it connects or is called off; Slippi's own matches time out as they always did)
  auto client = std::make_unique<NetplayClient>(addrs, ports, remote_count, (uint16_t)host_port_, is_host_, (uint8_t)local_player_index_,
                                                partner_of_, given && !local_peer.enabled);
  bool handed_over = false;
  while (!handed_over) {
    auto st = client->GetSlippiConnectStatus();
    if (st == NetplayClient::ConnectStatus::INITIATED) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      if (state_ != OPPONENT_CONNECTING) return;
      continue;
    }
    if (st != NetplayClient::ConnectStatus::CONNECTED) {
      if (local_peer.enabled) { fail("Could not connect to the local peer"); return; }
      if (given) { fail("Could not connect to the other players"); return; }
      if (search_settings_.mode == TEAMS) { fail("Timed out waiting for other players to connect"); return; }
      host::log("slippi: connection attempt failed, searching again");
      state_ = INITIALIZING;
      return;
    }
    { std::lock_guard<std::mutex> lk(result_mutex_); netplay_client_ = std::move(client); }
    handed_over = true;
  }
  state_ = CONNECTION_SUCCESS;
}


}  // namespace slippi
