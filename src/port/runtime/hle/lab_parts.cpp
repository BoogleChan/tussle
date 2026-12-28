// SPDX-License-Identifier: GPL-2.0-or-later
#include "lab_parts.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>

namespace lab_parts {
namespace fs = std::filesystem;
namespace {

const char* const kNames[26] = {"Falcon", "DK", "Fox", "G&W", "Kirby", "Bowser", "Link", "Luigi", "Mario",
                                "Marth", "Mewtwo", "Ness", "Peach", "Pikachu", "ICs", "Puff", "Samus", "Yoshi",
                                "Zelda", "Sheik", "Falco", "Y.Link", "Doc", "Roy", "Pichu", "Ganon"};
std::string name_of(int character) { return character >= 0 && character < 26 ? kNames[character] : "?"; }

// "Fox vs Peach 1:07": the time is the match's, as the timeline shows it.
std::string title(const Part& p) {
  const int32_t s = std::max<int32_t>(0, p.start - replay::kFirstFrame) / 60;
  char at[16];
  std::snprintf(at, sizeof at, " %d:%02d", s / 60, s % 60);
  return name_of(p.summary.players[p.you].character) + " vs " + name_of(p.summary.players[p.opponent].character) + at;
}

std::tm local_time(int64_t t) {
  std::tm out{};
  const std::time_t v = (std::time_t)t;
#ifdef _WIN32
  localtime_s(&out, &v);
#else
  localtime_r(&v, &out);
#endif
  return out;
}

int64_t file_time(const fs::path& p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return ec ? 0 : (int64_t)std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

}  // namespace

bool read(const fs::path& file, Part& out) {
  out = Part{};
  out.path = file;
  if (!replay::summarize(file.u8string(), out.summary) || !out.summary.lab.set) return false;
  out.you = out.summary.lab.you;
  out.still = out.summary.lab.still;
  out.opponent = -1;
  int players = 0;
  for (int i = 0; i < 4; ++i) {
    if (!out.summary.players[i].present) continue;
    ++players;
    if (i != out.you) out.opponent = i;
  }
  out.start = std::max(out.summary.clip_start, kEarliest);
  out.end = std::min(out.summary.last_frame, out.start + kMostFrames - 1);
  return players == 2 && out.you >= 0 && out.you < 4 && out.summary.players[out.you].present && out.opponent >= 0 && out.end > out.start;
}

fs::path write(const fs::path& folder, const std::string& source, int32_t start, int32_t end, int you, bool still, bool now,
               std::string* why) {
  std::error_code ec;
  const fs::path to = now ? folder / "now" : folder;
  fs::create_directories(to, ec);
  const fs::path work = to / (now ? "practice.slp" : "saving.part");
  replay::LabMark mark;
  mark.set = true;
  mark.you = you;
  mark.still = still;
  if (!replay::write_clip(source, std::max(start, kEarliest), end, work.u8string(), why, &mark)) return {};
  Part p;
  if (!read(work, p)) {
    fs::remove(work, ec);
    if (why) *why = "The Lab can't use this part";
    return {};
  }
  if (now) return work;
  std::string name = title(p);
  for (char& c : name) if (c == ':') c = '-';
  fs::path dest = folder / (name + ".slp");
  for (int n = 2; fs::exists(dest, ec) && n < 1000; ++n) dest = folder / (name + " (" + std::to_string(n) + ").slp");
  fs::rename(work, dest, ec);
  if (ec) { if (why) *why = "It could not be saved"; return {}; }
  return dest;
}

std::vector<Part> list(const fs::path& folder) {
  struct Known { uint64_t size = 0; int64_t time = 0; bool ok = false; Part part; };
  static std::map<fs::path, Known> known;
  std::vector<std::pair<int64_t, Part>> found;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code e2;
    const fs::path p = it->path();
    if (p.extension() != ".slp" || !it->is_regular_file(e2)) continue;
    Known& k = known[p];
    const uint64_t size = (uint64_t)it->file_size(e2);
    const int64_t time = file_time(p);
    if (k.size != size || k.time != time) {
      k.size = size;
      k.time = time;
      k.ok = read(p, k.part);
    }
    if (k.ok) found.emplace_back(time, k.part);
  }
  std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<Part> out;
  for (auto& f : found) out.push_back(std::move(f.second));
  return out;
}

std::array<uint8_t, kRecordingSize> recording(const Part& part) {
  // ExportMetadata as the game library lays it out (sourceport/game/training_ce/src/rec_data.h), little-endian.
  std::array<uint8_t, kRecordingSize> b{};
  auto put16 = [&](size_t at, int v) { b[at] = (uint8_t)v; b[at + 1] = (uint8_t)(v >> 8); };
  const auto& you = part.summary.players[part.you];
  const auto& cpu = part.summary.players[part.opponent];
  put16(0, 2);    // the version the Lab writes; no picture (width and height 0)
  b[6] = 1;       // the stage's hazards as in the match
  b[8] = (uint8_t)you.character;
  b[9] = (uint8_t)you.color;
  b[10] = (uint8_t)cpu.character;
  b[11] = (uint8_t)cpu.color;
  put16(12, part.summary.stage);
  int month = 0, day = 0, year = 0, hour = 0, minute = 0, second = 0;   // when the match was played
  if (std::sscanf(part.summary.start_at.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute, &second) == 6) {
    std::tm utc{};
    utc.tm_year = year - 1900; utc.tm_mon = month - 1; utc.tm_mday = day;
    utc.tm_hour = hour; utc.tm_min = minute; utc.tm_sec = second;
#ifdef _WIN32
    const int64_t t = (int64_t)_mkgmtime(&utc);
#else
    const int64_t t = (int64_t)timegm(&utc);
#endif
    if (t > 0) {
      const std::tm here = local_time(t);
      year = here.tm_year + 1900; month = here.tm_mon + 1; day = here.tm_mday;
      hour = here.tm_hour; minute = here.tm_min; second = here.tm_sec;
    }
  }
  b[16] = (uint8_t)month;
  b[17] = (uint8_t)day;
  put16(18, year);
  b[20] = (uint8_t)hour;
  b[21] = (uint8_t)minute;
  b[22] = (uint8_t)second;
  const std::string name = title(part);
  std::memcpy(&b[23], name.data(), std::min<size_t>(name.size(), 31));
  std::memcpy(&b[0x40], "SLPPART1", 8);
  return b;
}

}  // namespace lab_parts
