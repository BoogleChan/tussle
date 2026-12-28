// The lobby's part of the netplay client (see lobby_net.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_net.h"
#include "slippi_netplay_receive.h"
#include "host.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <enet/enet.h>
#include <algorithm>

namespace slippi {

// ---------------------------------------------------------------- who plays where
int LobbyNet::Setup(const std::vector<int8_t>& partner_of, uint8_t remote_player_count) {
  partners_ = partner_of.size() >= (size_t)PLAYER_COUNT_MAX;
  int heads = 0;
  for (int i = 0; i < REMOTE_PLAYER_MAX; ++i) {
    role_[i] = ROLE_HEAD;
    head_of_[i] = (int8_t)i;
    const int port = nc_.match_info_.remote[i].player_idx;
    const int head = partners_ && port < PLAYER_COUNT_MAX ? partner_of[(size_t)port] : -1;
    if (i >= remote_player_count || head < 0) {
      if (i < remote_player_count) { ++heads; if (partners_) heads_.push_back(i); }
      continue;
    }
    if (head == nc_.player_idx_) { role_[i] = ROLE_LOCAL; guests_.push_back((uint8_t)i); }
    else { role_[i] = ROLE_PARTNER; head_of_[i] = (int8_t)nc_.PlayerIdxFromPort((uint8_t)head); }
  }
  if (!partners_) return remote_player_count;
  host::log("slippi: netplay client: %d other PCs, %zu guests here", heads, guests_.size());
  return heads;
}

// ---------------------------------------------------------------- this PC's guests
void LobbyNet::SetGuestSelections(const std::vector<PlayerSelections>& s) {
  selections_ = s;
  if (selections_.size() > guests_.size()) selections_.resize(guests_.size());
}

// The guests' selections: taken here as a remote player's are (their queues start over with them) and sent to the
// other PCs under each guest's port.
void LobbyNet::ApplyGuestSelections() {
  for (size_t k = 0; k < selections_.size() && k < guests_.size(); ++k) {
    PlayerSelections s = selections_[k];
    const uint8_t idx = guests_[k];
    s.player_idx = nc_.match_info_.remote[idx].player_idx;
    {
      std::scoped_lock lock(nc_.selection_mutex_, nc_.timing_mutex_, nc_.pad_mutex_);
      receive::Selections(s, nc_.match_info_.remote[idx], nc_.remote_game_started_, idx, nc_.remote_pad_queue_[idx]);
      nc_.remote_pad_history_[idx].clear();
    }
    send_queue_[k].clear();
    auto spac = std::make_unique<Packet>();
    nc_.WriteSelections(*spac, s);
    nc_.SendAsync(std::move(spac));
  }
}

// The same frame's pads: here at once (a guest's inputs are as final as the local player's), and queued to go out with
// the local player's.
void LobbyNet::QueueGuestPads(int32_t frame, const uint8_t* wire) {
  if (guests_.empty()) return;
  static const uint8_t neutral[PAD_WIRE_SIZE] = {};
  std::lock_guard<std::mutex> lk(nc_.pad_mutex_);
  for (size_t k = 0; k < guests_.size(); ++k) {
    const uint8_t* w = wire ? wire + k * PAD_WIRE_SIZE : neutral;
    const uint8_t g = guests_[k];
    if (!nc_.remote_pad_queue_[g].empty() && nc_.remote_pad_queue_[g].front()->frame >= frame) continue;   // (a repeat)
    nc_.AddRemotePad(g, frame, w);
    send_queue_[k].push_front(std::make_unique<Pad>(frame, w));
  }
}

void LobbyNet::TrimGuestPads(int32_t min_ack) {
  for (size_t k = 0; k < guests_.size(); ++k)
    while (!send_queue_[k].empty() && send_queue_[k].back()->frame < min_ack) send_queue_[k].pop_back();
}

void LobbyNet::ClearGuestPads() {
  for (auto& q : send_queue_) q.clear();
}

// Every pad of this PC's players in one message: the layout is at NP_MSG_CRT_PADS (slippi_net.h).
bool LobbyNet::WritePads(Packet& packet) {
  if (guests_.empty()) return false;
  const auto& local = nc_.local_pad_queue_;
  const int32_t frame = local.front()->frame;
  packet << (uint8_t)NP_MSG_CRT_PADS << Wire(frame) << nc_.player_idx_ << local.front()->checksum_frame
         << local.front()->checksum << (uint8_t)(1 + guests_.size());
  packet << nc_.player_idx_ << (uint8_t)std::min<size_t>(local.size(), 255);
  size_t n = 0;
  for (auto& p : local) { if (n++ == 255) break; packet.append(p->buf, PAD_WIRE_SIZE); }
  for (size_t k = 0; k < guests_.size(); ++k) {
    // Only the frames up to the local player's newest (each guest pad was queued with one of its frames).
    std::vector<const Pad*> pads;
    for (auto& p : send_queue_[k]) if (p->frame <= frame && pads.size() < 255) pads.push_back(p.get());
    // The receiver takes them as the frames ending at `frame`: the newest must be `frame`.
    if (!pads.empty() && pads.front()->frame != frame) pads.clear();
    packet << nc_.match_info_.remote[guests_[k]].player_idx << (uint8_t)pads.size();
    for (const Pad* p : pads) packet.append(p->buf, PAD_WIRE_SIZE);
  }
  return true;
}

// ---------------------------------------------------------------- another PC's guests
// A PC with guests: its players' pads in one message. The sender's connection and timing are its first player's; each
// port's inputs go to that port's queue as Slippi's pad message does.
void LobbyNet::OnPads(Packet& packet, _ENetPeer* peer, uint64_t now_us) {
  int32_t frame, checksum_frame; uint32_t checksum; uint8_t sender, blocks;
  if (!(packet >> frame) || !(packet >> sender) || !(packet >> checksum_frame) || !(packet >> checksum) || !(packet >> blocks)) {
    host::log("slippi: pads packet too small");
    return;
  }
  const uint8_t spidx = nc_.PlayerIdxFromPort(sender);
  if (sender >= PLAYER_COUNT_MAX || spidx >= nc_.remote_player_count_ || !IsHead(spidx) || blocks == 0 || blocks > PLAYER_COUNT_MAX) {
    host::log("slippi: pads packet from invalid player %u", sender);
    return;
  }
  if (!nc_.player_active_[sender].load(std::memory_order_acquire)) return;
  const int32_t wire_frame = frame;
  if (!OurRound(&frame)) return;
  nc_.NoteRemoteFrame(spidx, frame, now_us);
  bool bad = false, any = false;
  {
    std::lock_guard<std::mutex> lk(nc_.pad_mutex_);
    if (Wire(frame) != wire_frame) return;   // a round began since
    for (uint8_t b = 0; b < blocks && !bad; ++b) {
      uint8_t port = 0, count = 0;
      if (!(packet >> port) || !(packet >> count)) { bad = true; break; }
      const uint8_t pidx = nc_.PlayerIdxFromPort(port);
      const size_t at = packet.position();
      if (at + (size_t)count * PAD_WIRE_SIZE > packet.size()) { bad = true; break; }
      // Only the sender's own port and its guests'.
      const bool ok = port < PLAYER_COUNT_MAX && pidx < nc_.remote_player_count_ &&
                      (pidx == spidx || (role_[pidx] == ROLE_PARTNER && head_of_[pidx] == (int8_t)spidx));
      if (ok && nc_.player_active_[port].load(std::memory_order_acquire)) {
        ReceivePads(pidx, frame, packet.data() + at, count, &bad);
        if (pidx == spidx) nc_.remote_checksums_[pidx] = {checksum_frame, checksum};
        any = true;
      }
      packet.skip((size_t)count * PAD_WIRE_SIZE);
    }
  }
  if (bad) { host::log("slippi: pads packet from player %u is malformed", sender); return; }
  if (any) {
    Packet ack;
    ack << (uint8_t)NP_MSG_SLIPPI_PAD_ACK << wire_frame << nc_.player_idx_;
    ENetPacket* epac = enet_packet_create(ack.data(), ack.size(), ENET_PACKET_FLAG_UNSEQUENCED);
    enet_peer_send(peer, 2, epac);
  }
}

// One port's inputs from a pads message: `count` of them, newest first, ending at `frame`; those newer than its queue's
// head are added, as Slippi's pad message does. A block short of them is left (it will come again). pad_mutex_ held.
void LobbyNet::ReceivePads(uint8_t pidx, int32_t frame, const uint8_t* inputs, int64_t count, bool* bad) {
  const auto& queue = nc_.remote_pad_queue_[pidx];
  const int32_t head = queue.empty() ? 0 : queue.front()->frame;
  const int64_t needed = (int64_t)frame - head;
  if (needed <= 0) return;
  if (needed > 128) { *bad = true; return; }
  if (needed > count) return;
  for (int64_t i = needed - 1; i >= 0; --i) nc_.AddRemotePad(pidx, (int32_t)(frame - i), inputs + i * PAD_WIRE_SIZE);
}

// Another PC lost: its guests with it.
void LobbyNet::DropGuestsOfLostPcs() {
  if (!partners_) return;
  for (int i = 0; i < nc_.remote_player_count_; ++i) {
    if (role_[i] != ROLE_PARTNER) continue;
    const uint8_t head = nc_.match_info_.remote[head_of_[i]].player_idx, port = nc_.match_info_.remote[i].player_idx;
    if (!nc_.player_active_[head].load(std::memory_order_acquire) && nc_.player_active_[port].load(std::memory_order_acquire))
      nc_.player_active_[port].store(false, std::memory_order_release);
  }
}

// ---------------------------------------------------------------- rounds
// Between the last match and the round's selections.
void LobbyNet::BeginRound() {
  const int32_t local_last = nc_.local_pad_queue_.empty() ? 0 : nc_.local_pad_queue_.front()->frame;
  int32_t remote_last[REMOTE_PLAYER_MAX] = {};
  {
    std::lock_guard<std::mutex> lk(nc_.timing_mutex_);
    for (int i = 0; i < nc_.remote_player_count_; ++i) remote_last[i] = nc_.remote_arrival_[i].frame;
  }
  size_t dropped = 0;
  {
    std::lock_guard<std::mutex> lk(nc_.pad_mutex_);
    const int32_t round = round_.load(std::memory_order_relaxed);
    round_.store(round == 127 ? 1 : round + 1, std::memory_order_release);   // never 0 again: that is a match without rounds
    for (int i = 0; i < nc_.remote_player_count_; ++i) {
      auto& queue = nc_.remote_pad_queue_[i];
      if (!queue.empty()) remote_last[i] = std::max(remote_last[i], queue.front()->frame);
      dropped += queue.size();
      queue.clear();
      // Who drops from here on is settled on by this round's inputs. Who had dropped (lobby_goes_on) is gone at its
      // first moment (RoundDespawn), also on a PC that had not settled on the frame yet.
      nc_.remote_pad_history_[i].clear();
      const uint8_t port = nc_.match_info_.remote[i].player_idx;
      if (port < PLAYER_COUNT_MAX && !IsLocal(i) && !nc_.player_active_[port].load(std::memory_order_acquire)) {
        nc_.despawn_frames_[port].store(kRoundDespawn, std::memory_order_release);
      }
    }
  }
  nc_.local_pad_queue_.clear();   // nothing of the match goes out under the round's number
  ClearGuestPads();
  round_stale_pads_.store(0, std::memory_order_relaxed);
  round_stale_acks_.store(0, std::memory_order_relaxed);
  round_noted_ = false;
  host::log("slippi: lobby round: the last match ended at frame %d here, %d from player 1; %zu of its inputs dropped",
            (int)local_last, (int)remote_last[0], dropped);
}

// A player lost around a round's start: the PCs may have heard different parts of it, all of them with no input yet
// (the game reads none before frame 76). So nobody despawns before a frame that is the same on every PC.
int32_t LobbyNet::RoundDespawn(int32_t frame) const {
  return InRound() ? std::max(frame, kRoundDespawn) : frame;
}

bool LobbyNet::OurRound(int32_t* wire_frame, bool ack) {
  const int32_t round = round_.load(std::memory_order_acquire);
  if (*wire_frame >> kRoundShift != round) {
    (ack ? round_stale_acks_ : round_stale_pads_).fetch_add(1, std::memory_order_relaxed);
    return round == 0 && *wire_frame < 0;   // (no frame of anyone's: Slippi's own checks)
  }
  *wire_frame &= (1 << kRoundShift) - 1;
  return true;
}

void LobbyNet::NoteLocalFrame(int32_t frame) {
  if (frame < 48 || round_noted_) return;
  round_noted_ = true;
  host::log("slippi: lobby round under way: %u inputs and %u acknowledgements of another round dropped",
            round_stale_pads_.load(std::memory_order_relaxed), round_stale_acks_.load(std::memory_order_relaxed));
}

// ---------------------------------------------------------------- the client's own lobby calls (slippi_net.h)
void NetplayClient::BeginLobbyRound() { lobby_->BeginRound(); }
void NetplayClient::SetGuestSelections(const std::vector<PlayerSelections>& s) { lobby_->SetGuestSelections(s); }
int NetplayClient::LocalGuestCount() const { return (int)lobby_->Guests().size(); }
int NetplayClient::LocalGuestPort(int k) const {
  const auto& guests = lobby_->Guests();
  return k >= 0 && k < (int)guests.size() ? match_info_.remote[guests[(size_t)k]].player_idx : -1;
}
bool NetplayClient::RemoteIsLocal(int i) const { return lobby_->IsLocal(i); }
int NetplayClient::RemoteConnection(int i) const { return lobby_->Carrier(i); }

}  // namespace slippi
