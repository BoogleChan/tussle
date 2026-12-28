// Slippi Online networking: SFML-compatible packets, the ENet netplay client, the matchmaking
// client and the user record. Ports of Dolphin's SlippiNetplay/SlippiMatchmaking/SlippiUser
// with the same wire formats, so the port can play against stock Slippi clients.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

struct _ENetHost;
struct _ENetPeer;

#include "slippi_mm_ws.h"
#include "early_input_rules.h"

namespace slippi {

constexpr int ROLLBACK_MAX_FRAMES = 7;
constexpr int ONLINE_LOCKSTEP_INTERVAL = 30;
constexpr int REMOTE_PLAYER_MAX = 3;
constexpr int PLAYER_COUNT_MAX = REMOTE_PLAYER_MAX + 1;
constexpr int PAD_FULL_SIZE = 0xC;    // the full pad report in the game's format
constexpr int PAD_INPUT_SIZE = 0x8;   // buttons, sticks and triggers: all an input suggestion has
constexpr int PAD_WIRE_SIZE = PAD_INPUT_SIZE + 1;   // the inputs and the RNG bits, what goes over the network per frame
// Player drops (Slippi 3.7.0). How many of a dropped player's latest inputs go to the other players:
// one client's inputs can only get 2 * 7 + 2 * 15 = 44 frames ahead of another's before the rollback
// limit halts the game, so this is plenty and still fits in one packet.
constexpr int DROP_REPORT_INPUT_COUNT = 64;
// How long to wait for the other players' reports about a dropped player before settling on their last input.
constexpr int DROP_REPORT_WAIT_MS = 300;
// How many frames after a dropped player's last input their fighter despawns: room for everyone to settle first.
constexpr int DROP_DESPAWN_FRAMES = 2 * 7 + 2;
constexpr uint8_t CHAT_MSG_CHAT_DISABLED = 0x10;
extern const char* const SLIPPI_SEMVER;   // netplay version this port speaks

enum NetMsg : uint8_t {
  NP_MSG_SLIPPI_PAD = 0x80, NP_MSG_SLIPPI_PAD_ACK = 0x81, NP_MSG_SLIPPI_MATCH_SELECTIONS = 0x82, NP_MSG_SLIPPI_CONN_SELECTED = 0x83,
  NP_MSG_SLIPPI_CHAT_MESSAGE = 0x84, NP_MSG_SLIPPI_COMPLETE_STEP = 0x85, NP_MSG_SLIPPI_SYNCED_STATE = 0x86,
  NP_MSG_SLIPPI_PAD_SUGGESTION = 0x87, NP_MSG_SLIPPI_PLAYER_DROP = 0x88,
  // Melee Unlocked's own messages, spoken the way Melee Unlocked 1.0.95 does so its builds and this one
  // recognise each other (Slippi Dolphin logs an unknown id and ignores it, so they are safe to send to
  // anyone). The build message says what the sender takes; early pads and pings go only to a peer whose
  // build message said it takes them.
  NP_MSG_MU_BUILD = 0xE0, NP_MSG_MU_EARLY_PAD = 0xE1, NP_MSG_MU_PING = 0xE2,
  // slippi-crt-recomp's own: a PC with guests in a lobby match (docs/lobby-design-2026-12-18.md, "Groups, guests and
  // profiles") sends all its players' pads in one message, in place of Slippi's pad message: frame, sender port,
  // checksum frame, checksum, a count of ports, then per port its number, a count of inputs and the inputs (newest
  // first, PAD_WIRE_SIZE each). Answered with Slippi's pad acknowledgement. Only our builds' lobby matches have guests.
  NP_MSG_CRT_PADS = 0xE8,
};

// sf::Packet wire format: integers big-endian, bool as one byte, strings as u32 length + bytes.
class Packet {
 public:
  Packet() = default;
  Packet(const uint8_t* data, size_t size) : buf_(data, data + size) {}
  void append(const void* data, size_t size);
  const uint8_t* data() const { return buf_.data(); }
  size_t size() const { return buf_.size(); }
  bool ok() const { return ok_; }
  explicit operator bool() const { return ok_; }
  size_t position() const { return pos_; }
  void skip(size_t n) { if (check(n)) pos_ += n; }
  Packet& operator<<(uint8_t v);
  Packet& operator<<(bool v) { return *this << (uint8_t)(v ? 1 : 0); }
  Packet& operator<<(uint16_t v);
  Packet& operator<<(uint32_t v);
  Packet& operator<<(int32_t v) { return *this << (uint32_t)v; }
  Packet& operator<<(const std::string& s);
  Packet& operator>>(uint8_t& v);
  Packet& operator>>(bool& v);
  Packet& operator>>(uint16_t& v);
  Packet& operator>>(uint32_t& v);
  Packet& operator>>(int32_t& v);
  Packet& operator>>(std::string& s);
 private:
  bool check(size_t n);
  std::vector<uint8_t> buf_;
  size_t pos_ = 0;
  bool ok_ = true;
};

struct Pad {
  int32_t frame = 0, checksum_frame = 0;
  uint32_t checksum = 0;
  uint8_t buf[PAD_FULL_SIZE] = {};
  explicit Pad(int32_t f) : frame(f) {}
  Pad(int32_t f, const uint8_t* data) : frame(f) { for (int i = 0; i < PAD_WIRE_SIZE; ++i) buf[i] = data[i]; }
  Pad(int32_t f, int32_t cf, uint32_t c, const uint8_t* data) : Pad(f, data) { checksum_frame = cf; checksum = c; }
};

struct RemotePadOutput {
  int32_t latest_frame = 0, checksum_frame = 0;
  uint32_t checksum = 0;
  uint8_t player_idx = 0;
  bool is_disconnected = false;
  int32_t despawn_frame = 0;   // the frame a dropped player's fighter despawns on, 0 until their last input is settled
  std::vector<uint8_t> data;
};


struct PlayerSelections {
  uint8_t player_idx = 0, character_id = 0, character_color = 0, team_id = 0;
  bool is_character_selected = false;
  uint16_t stage_id = 0;
  bool is_stage_selected = false;
  uint8_t alt_stage_mode = 0;
  uint32_t rng_offset = 0;
  int message_id = 0;
  bool error = false;
  void Merge(const PlayerSelections& s) {
    rng_offset = s.rng_offset;
    if (s.is_stage_selected) { stage_id = s.stage_id; is_stage_selected = true; alt_stage_mode = s.alt_stage_mode; }
    if (s.is_character_selected) { character_id = s.character_id; character_color = s.character_color; team_id = s.team_id; is_character_selected = true; }
  }
  void Reset() { character_id = character_color = team_id = 0; is_character_selected = false; stage_id = 0; is_stage_selected = false; rng_offset = 0; }
};

struct MatchInfo {
  PlayerSelections local;
  PlayerSelections remote[REMOTE_PLAYER_MAX];
  void Reset() { local.Reset(); for (auto& r : remote) r.Reset(); }
};

struct UserInfo {
  std::string uid, play_key, display_name, connect_code, latest_version;
  int port = 0;
  std::vector<std::string> chat_messages;
  bool is_bot = false;
  // Ranked standing from the match, which the game records in the replay (Slippi 3.7.0).
  float ranked_rating = 0, ranked_mmr = 0;
  uint32_t ranked_update_count = 0;
  uint16_t ranked_global_placement = 0, ranked_regional_placement = 0;
};

namespace account { struct Profile; }   // slippi_account.h
// The user record written by the Slippi Launcher (user.json in the Slippi user folder).
class User {
 public:
  explicit User(std::string user_dir);
  bool AttemptLogin(bool rediscover = false);  // Log In rechecks shared launcher folders too.
  // AttemptLogin(true) in two parts, for a caller that can't wait for the folders: Find on any thread, Adopt on the game's.
  static account::Profile Find(const std::string& user_dir);
  bool Adopt(const account::Profile& found);
  bool IsLoggedIn() const { return logged_in_; }
  UserInfo GetUserInfo() const { std::lock_guard<std::mutex> lock(mutex_); return info_; }
  // Until AttemptLogin(true) or Adopt finds an account again, in later runs too (a file in the user folder keeps it). The
  // Slippi Launcher's own sign-in is never changed.
  void LogOut();
  void OverwriteLatestVersion(const std::string& v) { std::lock_guard<std::mutex> lock(mutex_); info_.latest_version = v; }
  std::vector<std::string> GetUserChatMessages() const;
  static std::vector<std::string> GetDefaultChatMessages();
  const std::string& dir() const { return dir_; }
  // Refreshes display name, connect code, latest version and chat messages from Slippi's user
  // API on a background thread. user.json is only rewritten by the Slippi Launcher at login, so a
  // name changed on the website since then is stale in it; the server's copy is what the opponent
  // and the in-game name tag already show.
  void RefreshFromServer();
  // Fetch the current server version, with the existing offline-account fallback.
  using VersionFetch = bool (*)(const std::string&, std::string*, int*);
  bool CheckOnlineCompatibility(std::string* error, VersionFetch fetch = nullptr);
  // One verification shared by a search, its peer connection and first game. A reset starts
  // fresh verification for the next search/rematch, including after a cancelled request.
  bool CheckSessionCompatibility(std::string* error, VersionFetch fetch = nullptr);
  // Game thread only: 0 checking, 1 approved, -1 refused. Also covers rematches which reuse
  // a peer connection. Checking never blocks the character-select/render thread.
  int PollOnlineCompatibility(std::string* error, VersionFetch fetch = nullptr);
  void ResetOnlineCompatibility() { ++compatibility_generation_; compatibility_done_ = false; }
 private:
  std::string dir_;
  std::string account_file_;
  bool account_discovered_ = false;
  bool stay_out_ = false;   // the player logged out
  void StayOut(bool out);
  bool Take(const account::Profile& profile);
  UserInfo info_;
  bool logged_in_ = false;
  mutable std::mutex mutex_;
  std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
  bool compatibility_done_ = false, compatibility_ok_ = false;
  std::atomic<uint64_t> compatibility_generation_{0};
  std::string compatibility_error_;
  std::mutex compatibility_request_mutex_;
  uint64_t verified_generation_ = ~uint64_t{0};
  bool verified_ok_ = false;
  std::string verified_error_;
  bool CheckSessionCompatibilityAt(uint64_t generation, std::string* error, VersionFetch fetch);
  // Destroyed before the fields used by their workers: no detached access to a destroyed User.
  std::future<void> refresh_;
  struct VersionResult { bool ok; std::string error; uint64_t generation; };
  std::future<VersionResult> compatibility_;
};

// Connect-code history (direct-codes.json / teams-codes.json in the user folder).
class DirectCodes {
 public:
  DirectCodes(std::string path);
  std::string get(int index) const;
  int length() const { return (int)codes_.size(); }
  void AddOrUpdateCode(const std::string& code);
 private:
  void Load();
  void Save();
  std::string path_;
  std::vector<std::string> codes_;
};

class LobbyNet;   // our lobby matches' additions: guests, rounds (online/lobby_net.h)

class NetplayClient {
 public:
  enum class ConnectStatus { UNSET, INITIATED, CONNECTED, FAILED, DISCONNECTED };
  enum class DisconnectReason : uint32_t { UNSPECIFIED = 0, POOR_PERFORMANCE = 1 };

  // partner_of (lobby matches with guests): per port, the port whose PC it plays on when it is not that PC's first
  // player, else -1. The addresses are then only those PCs' first players' (in port order); this PC's guests are
  // remotes whose pads it adds itself (SendSlippiPad), another PC's come in that PC's pad message. Empty: every remote
  // is a PC of its own (Slippi's matches).
  NetplayClient(std::vector<std::string> addrs, std::vector<uint16_t> ports, uint8_t remote_player_count, uint16_t local_port,
                bool is_decider, uint8_t player_idx, const std::vector<int8_t>& partner_of = {}, bool keep_trying = false);
  ~NetplayClient();
  // A lobby match's connection (keep_trying): how it is going, for the window on the stage select. try_no: 1 on the
  // first try, one more each time 8 seconds pass with a PC not reached; connected: one bit per other PC, in the
  // ticket's order; pcs: how many other PCs. False when no lobby match is connecting.
  static bool LinkProgress(int* try_no, uint32_t* connected, int* pcs);
  // The relay (online/lobby_relay.h): other PC `slot` (the ticket's order) is to be reached at 127.0.0.1:port, its
  // stand-in on this PC, in place of its own address; 0: its own address. A PC already connected is left as it is.
  static void SetRelayPort(int slot, uint16_t port);
  bool Relayed() const { return relayed_.load(std::memory_order_acquire); }

  bool IsDecider() const { return is_decider_; }
  uint8_t LocalPlayerPort() const { return player_idx_; }
  ConnectStatus GetSlippiConnectStatus() const { return status_.load(std::memory_order_acquire); }
  std::vector<int> GetFailedConnections() const { return failed_connections_; }
  void StartSlippiGame();
  // guest_wire: this PC's guests' pads for the same frame (LocalGuestCount() of them, PAD_WIRE_SIZE each, in remote
  // order); null: neutral pads.
  void SendSlippiPad(std::unique_ptr<Pad> pad, const uint8_t* guest_wire = nullptr);
  // Lobby matches only (online/lobby_net.cpp). The room's next round on this connection (Sudden Death, the runback):
  // before its selections are sent. From here on what this side sends names its round, and what is of another round is
  // dropped (LobbyNet::OurRound).
  void BeginLobbyRound();
  // This PC's guests: how many, and each one's netplay port, in remote order; and their selections: kept for every
  // round, taken as received here and sent to the others (SetMatchSelections sends them again with this PC's player's).
  int LocalGuestCount() const;
  int LocalGuestPort(int k) const;
  void SetGuestSelections(const std::vector<PlayerSelections>& s);
  // Input suggestions: the newest local input between frames, from the simulation and adapter threads.
  void SendSlippiPadSuggestion(int32_t target_frame, uint32_t seq, const uint8_t* pad);
  // Repeats a dropped player's settled last input up to this frame, in the queue the real inputs use.
  void FillDroppedPlayerInputs(int32_t frame);
  uint64_t GetPingUs(int index) const { return index >= 0 && index < REMOTE_PLAYER_MAX ? ping_us_[index].load(std::memory_order_relaxed) : 0; }
  void SetMatchSelections(PlayerSelections& s);
  std::unique_ptr<RemotePadOutput> GetSlippiRemotePad(int index, int max_frame_count);
  void DropOldRemoteInputs(int32_t finalized_frame);
  std::unordered_map<uint8_t, bool> GetActivePlayerIndices() const;
  void ForceDisconnectPlayer(uint8_t player_idx);
  void ForceDisconnect(DisconnectReason reason = DisconnectReason::UNSPECIFIED);
  DisconnectReason GetDisconnectReason() const { return (DisconnectReason)disconnect_reason_.load(std::memory_order_acquire); }
  // A copy: the network thread merges the remote players' selections while the game reads them.
  MatchInfo GetMatchInfo() { std::lock_guard<std::mutex> lk(selection_mutex_); return match_info_; }
  PlayerSelections GetSlippiRemoteChatMessage(bool chat_enabled);
  uint8_t GetSlippiRemoteSentChatMessage(bool chat_enabled);
  int32_t CalcTimeOffsetUs();
  // After this side stood still for inputs the samples are of the gap as it was before the wait: dropped, so
  // time sync reads the gap as it is now. TimeOffsetSamples: the fewest any counted player has since.
  void ResetTimeOffsets();
  int TimeOffsetSamples();
  double GetAndResetAvgPingMs();
  int LastPingMs() const { return (int)(last_ping_ms_.load(std::memory_order_relaxed)); }
  // Each remote player's last ping (Teams has up to three), and how many there are. UI thread safe.
  int RemotePingMs(int index) const {
    return index >= 0 && index < REMOTE_PLAYER_MAX ? (int)remote_ping_ms_[index].load(std::memory_order_relaxed) : 0;
  }
  int RemoteCount() const { return (int)remote_count_seen_.load(std::memory_order_relaxed); }
  // The ping display (gx_osd.h): a remote's netplay player index (its port in the ticket, 0-based), whether it plays on
  // this PC (a guest: no ping of its own), and the remote whose connection it shares (itself, or its PC's first player).
  int RemotePlayerIndex(int i) const { return i < (int)player_idx_ ? i : i + 1; }
  bool RemoteIsLocal(int i) const;
  int RemoteConnection(int i) const;
  // The online late controller read (host/late_read.h): how early the other players' pads for `frame`
  // arrived, in ms (negative: still on the way), judged from the newest pad each has sent. False until
  // every active remote player has sent one this game.
  bool RemotePadEarlyMs(int32_t frame, double* early_ms);
  // Early inputs (host/early_input.h) to the peers whose build takes them; queued, any thread.
  void SendEarlyPad(int32_t target, const uint8_t pad[host::early_input::kPadBytes]);
  // The early pads held for remote `index` for frames after `latest` (its newest confirmed frame).
  void EarlyPads(int index, int32_t latest, std::vector<host::early_input::Entry>& out);
  // Every remote player's build takes early pads (they get those, not Slippi's input suggestions).
  bool AllRemotesTakeEarlyPads();
  // The ping measured before the match from Melee Unlocked pings (0 until one came back), and ENet's own
  // round-trip estimate of the connection.
  int PreMatchPingMs() const { return (int)prematch_ping_ms_.load(std::memory_order_relaxed); }
  int ConnectionPingMs() const { return (int)connection_ping_ms_.load(std::memory_order_relaxed); }
  // Remote `index`'s build message: whether it came, and whether that build answers pre-match pings
  // (Melee Unlocked's and ours do; Slippi Dolphin sends no build message).
  void RemoteBuildPings(int index, bool* received, bool* pings);
  void SendChatMessage(int message_id);
  void SendAsync(std::unique_ptr<Packet> packet);
  uint8_t remote_sent_chat_message_id = 0;
  uint64_t ConnectedAtMs() const { return connected_at_ms_.load(std::memory_order_acquire); }

 private:
  struct FrameTiming { int32_t frame = 0; uint64_t time_us = 0; };
  struct FrameOffsetData { int idx = 0; std::vector<int32_t> buf; };
  struct ActiveConnectionInfo { uint8_t player_idx = 0; bool is_disconnected = false; };

  uint8_t PlayerIdxFromPort(uint8_t port) const { return port > player_idx_ ? port - 1 : port; }
  friend class LobbyNet;
  const std::unique_ptr<LobbyNet> lobby_;   // always there; does nothing in a Slippi match
  const bool keep_trying_ = false;          // a lobby match: the connection is tried until it is made (ThreadFunc)
  std::atomic<uint32_t> early_seq_{0};      // and its early pads are numbered (SendEarlyPad)
  std::atomic<bool> relayed_{false};        // a PC is reached through the room's relay: no early pads (they would fill it)
  void NoteRemoteFrame(uint8_t pidx, int32_t frame, uint64_t now_us);     // network thread: time sync
  void OnData(Packet& packet, _ENetPeer* peer);
  void Send(Packet& packet);
  void Disconnect();
  void ThreadFunc();
  bool AreAllPeersDisconnectedForKey(const std::string& key);
  bool AreAllConnectionsDisconnected();
  void WriteSelections(Packet& p, const PlayerSelections& s);
  std::unique_ptr<PlayerSelections> ReadSelections(Packet& p);
  std::unique_ptr<PlayerSelections> ReadChatMessage(Packet& p);
  void AddRemotePad(uint8_t pidx, int32_t frame, const uint8_t* data);   // pad_mutex_ held
  bool ProcessPlayerDrops();                                             // network thread
  void SendPlayerDropReport(uint8_t port);                                // network thread
  void AddPlayerDropReportInputs(uint8_t pidx, int32_t last_frame, uint8_t count, const uint8_t* inputs);

  std::mutex pad_mutex_, ack_mutex_, async_mutex_;
  // timing_mutex_: last_frame_timing_, has_game_started_, frame_offset_data_ (network thread and game
  // thread). chat_mutex_: remote_chat_message_selection_. selection_mutex_: match_info_ (the network
  // thread merges remote selections, the game thread reads, resets and sets its own; the player_idx
  // fields are written once in the constructor and read without it).
  // Selection receipt takes selection_mutex_, timing_mutex_ and pad_mutex_ together so its
  // pre-start decision and queue reset are atomic. Other locks are taken alone, except
  // chat_mutex_ then async_mutex_ (the chat-disabled reply is queued under chat_mutex_).
  // async_mutex_ is never held while taking another, so no two are ever taken in opposite orders.
  std::mutex timing_mutex_, chat_mutex_, selection_mutex_;
  std::deque<std::unique_ptr<Packet>> async_queue_;
  _ENetHost* client_ = nullptr;
  std::vector<_ENetPeer*> server_;
  std::thread thread_;
  uint8_t remote_player_count_ = 0;
  std::atomic<bool> do_loop_{true};
  bool is_decider_ = false, has_game_started_ = false;
  std::array<bool, REMOTE_PLAYER_MAX> remote_game_started_{};   // under timing_mutex_
  uint8_t player_idx_ = 0;
  std::unordered_map<std::string, std::map<_ENetPeer*, ActiveConnectionInfo>> active_connections_;
  std::atomic<bool> player_active_[PLAYER_COUNT_MAX] = {};
  std::deque<std::unique_ptr<Pad>> local_pad_queue_;
  std::deque<std::unique_ptr<Pad>> remote_pad_queue_[REMOTE_PLAYER_MAX];
  // Each remote player's latest inputs, most recent first (pad_mutex_). The queue above only holds what the
  // game may still need; this also has what another client may still be missing if the player drops.
  std::deque<Pad> remote_pad_history_[REMOTE_PLAYER_MAX];
  // Player drops, by port: the despawn frame published to the game thread (0 until settled), and when the
  // network thread lost the player.
  std::atomic<int32_t> despawn_frames_[PLAYER_COUNT_MAX] = {};
  uint64_t player_drop_times_ms_[PLAYER_COUNT_MAX] = {};
  struct ChecksumEntry { int32_t frame = 0; uint32_t value = 0; } remote_checksums_[REMOTE_PLAYER_MAX];
  std::atomic<uint64_t> ping_us_[REMOTE_PLAYER_MAX] = {};
  std::atomic<uint64_t> ping_sample_sum_us_{0}, ping_sample_count_{0};
  std::atomic<uint32_t> last_ping_ms_{0};
  // Melee Unlocked's build message from each remote player (build_mutex_), and the early pads they sent
  // (pad_mutex_).
  struct RemoteBuild { bool received = false, early_pads = false, pings = false, static_engine = false; };
  std::mutex build_mutex_;
  RemoteBuild remote_build_[REMOTE_PLAYER_MAX];
  host::early_input::Buffer early_pads_[REMOTE_PLAYER_MAX];
  std::deque<uint32_t> prematch_samples_;   // network thread
  std::atomic<uint32_t> prematch_ping_ms_{0}, connection_ping_ms_{0};
  void SendBuild();
  void SendPrematchPing();
  std::atomic<uint32_t> remote_ping_ms_[REMOTE_PLAYER_MAX] = {};
  std::atomic<uint8_t> remote_count_seen_{0};
  int32_t last_frame_acked_[REMOTE_PLAYER_MAX] = {};
  FrameOffsetData frame_offset_data_[REMOTE_PLAYER_MAX];
  FrameTiming last_frame_timing_[REMOTE_PLAYER_MAX];
  FrameTiming remote_arrival_[REMOTE_PLAYER_MAX];   // timing_mutex_: each remote player's newest pad frame and when it came
  std::deque<FrameTiming> ack_timers_[REMOTE_PLAYER_MAX];
  std::atomic<ConnectStatus> status_{ConnectStatus::UNSET};
  std::atomic<uint32_t> pending_disconnect_reason_{0}, disconnect_reason_{0};
  std::vector<int> failed_connections_;
  MatchInfo match_info_;
  std::unique_ptr<PlayerSelections> remote_chat_message_selection_;
  std::atomic<uint64_t> connected_at_ms_{0};
};

class Matchmaking {
 public:
  // Slippi's mode ids.
  enum OnlinePlayMode { RANKED = 0, UNRANKED = 1, DIRECT = 2, TEAMS = 3, PARTY = 4 };
  enum ProcessState { IDLE, INITIALIZING, MATCHMAKING, OPPONENT_CONNECTING, CONNECTION_SUCCESS, ERROR_ENCOUNTERED };
  struct MatchSearchSettings {
    OnlinePlayMode mode = UNRANKED;
    std::string connect_code;
    // A match already arranged elsewhere (the YouGame lobby, online/lobby_service.cpp): its get-ticket-resp
    // (JSON text) and the UDP port its addresses were found on. Slippi's servers are not asked; the players
    // connect to each other directly from the ticket's addresses.
    std::string ticket;
    uint16_t ticket_port = 0;
  };
  struct MatchmakeResult { std::string id; std::vector<UserInfo> players; std::vector<uint16_t> stages; uint32_t items = 0; };
  // The match a get-ticket-resp describes, read without trusting any of it. ok is false (and error
  // says why) unless there are 2 to 4 players, every port is 1..4 and used once, and one of them is
  // the local player; then no count or index taken from it can pass the fixed per-player arrays.
  struct ParsedTicket {
    bool ok = false;
    std::string error;
    std::string match_id;
    std::vector<UserInfo> players;          // in the ticket's order
    int local_player_index = 0;             // the local player's port - 1
    std::vector<std::string> remote_ips;    // "ip:port" per remote PC, in the ticket's order (a PC's guests have none)
    std::vector<int8_t> partner_of;         // per port: the port of the PC's first player it plays with, else -1
                                            // (empty: no guests anywhere)
    int remote_count = 0;                   // the other players, guests too
    bool is_host = false;
    std::vector<uint16_t> stages;
    uint32_t items = 0;
  };
  // Pure parsing of a get-ticket-resp body (JSON text). Never throws; no sockets, no state.
  static ParsedTicket ParseTicket(const std::string& json_text);
  // Local test peering (no matchmaking server): fixed player index, local port and the address of
  // every other player ("ip:port", in player-index order with the local player left out). One
  // remote is a two-player match; three is a four-player (Teams) match.
  struct LocalPeer {
    bool enabled = false;
    int local_index = 0;
    uint16_t local_port = 0;
    std::vector<std::string> remotes;
    int test_stage = -1;  // deterministic stage selection for local regression runs only
  };

  explicit Matchmaking(User* user);
  ~Matchmaking();
  void FindMatch(MatchSearchSettings settings);
  ProcessState GetMatchmakeState() const { return state_; }
  std::string GetErrorMessage() const { std::lock_guard<std::mutex> lk(result_mutex_); return error_msg_; }
  bool IsSearching() const { return state_ == INITIALIZING || state_ == MATCHMAKING || state_ == OPPONENT_CONNECTING; }
  std::unique_ptr<NetplayClient> GetNetplayClient() { std::lock_guard<std::mutex> lk(result_mutex_); return std::move(netplay_client_); }
  int LocalPlayerIndex() const { std::lock_guard<std::mutex> lk(result_mutex_); return local_player_index_; }
  std::vector<UserInfo> GetPlayerInfo() const { std::lock_guard<std::mutex> lk(result_mutex_); return player_info_; }
  std::string GetPlayerName(uint8_t port) const {
    std::lock_guard<std::mutex> lk(result_mutex_);
    return port < player_info_.size() ? player_info_[port].display_name : "";
  }
  std::vector<uint16_t> GetStages() const { std::lock_guard<std::mutex> lk(result_mutex_); return allowed_stages_; }
  // Never more than REMOTE_PLAYER_MAX: callers index fixed per-remote arrays with it.
  uint8_t RemotePlayerCount() const {
    std::lock_guard<std::mutex> lk(result_mutex_);
    const size_t n = player_info_.empty() ? 0 : player_info_.size() - 1;
    return (uint8_t)(n < (size_t)REMOTE_PLAYER_MAX ? n : (size_t)REMOTE_PLAYER_MAX);
  }
  // True when every player but the local one is a bot (asked every frame of a match: no copy).
  bool AllRemotesAreBots() const {
    std::lock_guard<std::mutex> lk(result_mutex_);
    for (size_t i = 0; i < player_info_.size(); ++i) { if ((int)i == local_player_index_) continue; if (!player_info_[i].is_bot) return false; }
    return true;
  }
  MatchmakeResult GetMatchmakeResult() const { std::lock_guard<std::mutex> lk(result_mutex_); return mm_result_; }
  // As Slippi's: Ranked plays Unranked's rules (legal characters, the stage list).
  static bool IsFixedRulesMode(OnlinePlayMode m) { return m == UNRANKED || m == RANKED || m == PARTY; }
  static LocalPeer local_peer;          // set from the command line for local 2-4 instance tests
  static uint16_t forced_port;          // 0 = random 41000..50999
  // False in hidden or scripted runs unless --allow-matchmaking: an automated run must never
  // queue on Slippi's servers by accident (local peering is unaffected).
  static bool server_allowed;

 private:
  void MatchmakeThread();
  void startMatchmaking();
  void handleMatchmaking();
  void startLegacyMatchmaking(const UserInfo& me);   // MELEE_TEST_MM_HOST: the ENet stand-in for tests
  void handleLegacyMatchmaking();
  bool stunBindingRequest(uint32_t ip, uint16_t port, mmws::StunAddress& out);
  void sendStunKeepalive();
  void handleConnecting();
  void disconnectFromServer();
  void terminateMmConnection();
  struct Ticket;                          // a get-ticket-resp body (defined in slippi_net.cpp)
  bool ingest_ticket(const Ticket& ticket);   // false: the ticket was refused and the search has failed
  void fail(const std::string& message);      // the search ends with this error text

  User* user_;
  _ENetHost* client_ = nullptr;
  _ENetPeer* server_ = nullptr;
  bool is_mm_connected_ = false;
  std::atomic<bool> is_mm_terminated_{false};
  std::thread thread_;
  MatchSearchSettings search_settings_;
  std::atomic<ProcessState> state_{IDLE};
  // result_mutex_: what the game thread reads of a search while the matchmaking thread works:
  // error_msg_, local_player_index_, mm_result_, player_info_, allowed_stages_, netplay_client_.
  // The matchmaking thread builds a result aside and swaps it in complete, and stores the error text
  // before the state that announces it. It is a leaf lock: nothing else is taken while it is held
  // (not the user record's mutex, none of the netplay client's), and no netplay client is created or
  // destroyed under it. The matchmaking thread is the only writer after FindMatch, so it reads its
  // own copies without the lock.
  mutable std::mutex result_mutex_;
  std::string error_msg_;
  int local_player_index_ = 0;
  MatchmakeResult mm_result_;
  std::vector<UserInfo> player_info_;
  std::vector<uint16_t> allowed_stages_;
  std::unique_ptr<NetplayClient> netplay_client_;
  // Matchmaking thread only.
  std::unique_ptr<mmws::Session> session_;   // the WebSocket search (Slippi 3.7.0)
  bool has_stun_addr_ = false;               // a STUN server known to answer, for the queue's keepalives
  uint32_t stun_ip_ = 0;                     // network order, as ENet keeps it
  uint16_t stun_port_ = 0;
  uint64_t last_keepalive_ms_ = 0;
  int host_port_ = 0;
  std::vector<std::string> remote_ips_;
  std::vector<int8_t> partner_of_;   // the ticket's (ParsedTicket::partner_of)
  int remote_count_ = 0;
  bool is_host_ = false;
};

// Helpers shared with the EXI device.
uint64_t time_us();
uint64_t time_ms();
std::string utf8_to_shiftjis(const std::string& s);
std::string shiftjis_to_utf8(const std::string& s);
std::string convert_string_for_game(const std::string& input, int length);
std::string truncate_length_char(const std::string& input, int length);
std::string convert_connect_code_for_game(const std::string& input);
bool enet_ready();   // initializes ENet once
// Input suggestions for a controller that is not on the GameCube adapter: a thread reads the local
// player's game port about once a millisecond (host::input_read_devices) while an online game runs.
void start_suggestion_sampler();
void stop_suggestion_sampler();

}  // namespace slippi
