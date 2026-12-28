// The stage's song in a lobby room that shares its songs (stage_music.h): what this game is in the match being loaded,
// and the name a song file goes by between the room's games. The lobby's side sets stage_music::set_room with these, its
// own "song" note as Room::tell and service::file_path, and calls stage_music::room_said when the owner's note comes.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "stage_music.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <vector>

#include "lobby_service.h"
#include "sha256.h"

namespace stage_music {

// In a room's match, with the lobby's File sync on: the owner's game picks, the others follow. Anything else (no room,
// File sync off, a match this player is not in, solo practice beside a room): this PC's own lists, as offline.
Role lobby_role() {
  const online::lobby::service::View v = online::lobby::service::view();
  if (!v.in_room || !v.file_sync || !v.playing) return kAlone;
  return v.is_owner ? kOwner : kFollows;
}

// The SHA-256 of a file of this PC's, in hex, as file sync names it; "" when it cannot be read. Kept by path, size and
// time, so a song is read once.
std::string file_hash(const std::string& path) {
  namespace fs = std::filesystem;
  struct Known { uint64_t size = 0; fs::file_time_type time; std::string hash; };
  static std::mutex mutex;
  static std::map<std::string, Known> known;
  std::error_code ec;
  const fs::path p = fs::u8path(path);
  const uint64_t size = fs::file_size(p, ec);
  if (ec || size == 0 || size > 64u * 1024 * 1024) return {};
  const fs::file_time_type time = fs::last_write_time(p, ec);
  {
    std::lock_guard<std::mutex> lock(mutex);
    const auto it = known.find(path);
    if (it != known.end() && it->second.size == size && it->second.time == time) return it->second.hash;
  }
  std::vector<uint8_t> bytes((size_t)size);
  std::ifstream f(p, std::ios::binary);
  f.read((char*)bytes.data(), (std::streamsize)size);
  if ((uint64_t)f.gcount() != size) return {};
  Known k;
  k.size = size; k.time = time;
  k.hash = online::Sha256::hex(online::Sha256::of(bytes.data(), bytes.size()));
  std::lock_guard<std::mutex> lock(mutex);
  if (known.size() > 2000) known.clear();
  known[path] = k;
  return k.hash;
}

}  // namespace stage_music
