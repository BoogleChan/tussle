// The lobby's part of the netplay client: what our lobby matches add to Slippi's netcode, kept out of
// hle/slippi_net.cpp so that file follows Slippi's and can take its updates (docs/codebase-notes.md, "Slippi's
// netcode and ours"). slippi_net.cpp calls it at the places marked "lobby:". Two features:
//   Guests   several players on one PC (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles"). A guest has
//            no connection of its own: its PC's first player's carries it (NP_MSG_CRT_PADS).
//   Rounds   another game on the same connection (Sudden Death, the runback).
// In a Slippi match there are no guests and no rounds: every call returns at once and changes nothing.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "slippi_net.h"

namespace slippi {

class LobbyNet {
 public:
  explicit LobbyNet(NetplayClient& client) : nc_(client) {}

  // ---- who plays where. Set once, before the network thread starts; any thread after that.
  // partner_of: see NetplayClient's constructor. Returns how many other PCs there are to connect to.
  int Setup(const std::vector<int8_t>& partner_of, uint8_t remote_player_count);
  bool HasPartners() const { return partners_; }
  // A remote with a connection of its own (every remote of a Slippi match).
  bool IsHead(int i) const { return i >= 0 && i < REMOTE_PLAYER_MAX && role_[i] == ROLE_HEAD; }
  // A guest of this PC.
  bool IsLocal(int i) const { return i >= 0 && i < REMOTE_PLAYER_MAX && role_[i] == ROLE_LOCAL; }
  // The remote whose connection carries remote i: itself, or its PC's first player.
  int Carrier(int i) const { return i >= 0 && i < REMOTE_PLAYER_MAX && role_[i] == ROLE_PARTNER && head_of_[i] >= 0 ? head_of_[i] : i; }
  // The remote that connection k (server_) belongs to.
  int RemoteOfConnection(int k) const { return heads_.empty() ? k : heads_[(size_t)k]; }
  const std::vector<uint8_t>& Guests() const { return guests_; }   // this PC's guests' remote indices, ascending

  // ---- this PC's guests: game thread.
  void SetGuestSelections(const std::vector<PlayerSelections>& s);
  void ApplyGuestSelections();                                  // with this PC's player's, every round
  void QueueGuestPads(int32_t frame, const uint8_t* wire);      // the same frame's pads as the local player's
  void TrimGuestPads(int32_t min_ack);
  void ClearGuestPads();
  bool WritePads(Packet& packet);                               // NP_MSG_CRT_PADS; false: no guests, send Slippi's message

  // ---- another PC's guests: network thread.
  void OnPads(Packet& packet, _ENetPeer* peer, uint64_t now_us);   // NP_MSG_CRT_PADS, after its id
  void DropGuestsOfLostPcs();

  // ---- rounds. BeginRound is the game thread's.
  // Nothing in Slippi's packets names its game, only a frame, and the last match's last packets are still on their way
  // when a round begins. A late acknowledgement of frame 23, taken for the round's, makes its first inputs look
  // delivered: they are never sent, and both games wait for each other. So from the first round on the frame in a
  // packet carries the round's number above it, and only this round's packets count: an older one's are late, a newer
  // one's come again until this side is there. A match without rounds sends exactly Slippi's packets.
  void BeginRound();
  bool InRound() const { return round_.load(std::memory_order_acquire) != 0; }
  int32_t Wire(int32_t frame) const { return frame | round_.load(std::memory_order_acquire) << kRoundShift; }
  bool OurRound(int32_t* wire_frame, bool ack = false);         // takes the number off; false: another round's
  // Within a round, the frame a lost player's fighter leaves on: `frame`, but never one before all PCs agree.
  int32_t RoundDespawn(int32_t frame) const;
  void NoteLocalFrame(int32_t frame);                           // the round is under way: a line in the log

 private:
  static constexpr int kRoundShift = 24;                        // frames below it, 1 to 127 above it
  static constexpr int32_t kRoundDespawn = 96;                  // past the frames with no input (76), and DROP_DESPAWN_FRAMES
  enum : uint8_t { ROLE_HEAD = 0, ROLE_LOCAL = 1, ROLE_PARTNER = 2 };
  void ReceivePads(uint8_t pidx, int32_t frame, const uint8_t* inputs, int64_t count, bool* bad);   // pad_mutex_ held

  NetplayClient& nc_;
  bool partners_ = false;
  uint8_t role_[REMOTE_PLAYER_MAX] = {};
  int8_t head_of_[REMOTE_PLAYER_MAX] = {};
  std::vector<int> heads_;                                      // the remotes with a connection, in connection order
  std::vector<uint8_t> guests_;
  std::deque<std::unique_ptr<Pad>> send_queue_[REMOTE_PLAYER_MAX];   // by guest (guests_ order); game thread
  std::vector<PlayerSelections> selections_;                    // game thread
  std::atomic<int32_t> round_{0};                               // 0: the match itself. Changed with pad_mutex_ held
  bool round_noted_ = true;                                     // game thread
  std::atomic<uint32_t> round_stale_pads_{0}, round_stale_acks_{0};
};

}  // namespace slippi
