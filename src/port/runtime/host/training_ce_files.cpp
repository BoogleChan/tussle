// Training CE's art files from the player's disc: see training_ce_files.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "training_ce_files.h"

#include <cstring>
#include <fstream>
#include <sstream>

namespace host_training_ce {

bool build_from(const Archive* archives, size_t archive_count, const char* const* disc_files, size_t disc_count,
                const ReadDiscFile& read, const Sha1& sha1, std::vector<File>& result, std::string* why) {
  result.clear();
  std::vector<File> out;   // handed over only when every archive is built
  for (size_t a = 0; a < archive_count; ++a) {
    const Archive& ar = archives[a];
    std::vector<uint8_t> data(ar.data_size);
    for (uint32_t i = 0; i < ar.object_count; ++i) {
      const Object& o = ar.objects[i];
      if (uint64_t(o.at) + o.size > ar.data_size) { *why = std::string(ar.name) + ": a broken object table"; return false; }
      if (o.own >= 0) {
        if (uint64_t(o.own) + o.size > ar.own_size) { *why = std::string(ar.name) + ": a broken object table"; return false; }
        std::memcpy(data.data() + o.at, ar.own + o.own, o.size);
        continue;
      }
      if (o.disc >= disc_count) { *why = std::string(ar.name) + ": a broken object table"; return false; }
      std::vector<uint8_t> piece;
      if (!read(disc_files[o.disc], o.from, o.size, piece) || piece.size() != o.size) {
        *why = std::string("the disc has no ") + disc_files[o.disc] + " of Melee NTSC 1.02's size";
        return false;
      }
      if (sha1(piece) != o.sha1) {
        *why = std::string(disc_files[o.disc]) + " is not Melee NTSC 1.02's";
        return false;
      }
      std::memcpy(data.data() + o.at, piece.data(), o.size);
      uint32_t p = o.patch_first;   // [u32 offset, u32 length, bytes] little-endian
      for (uint32_t k = 0; k < o.patch_count; ++k) {
        uint32_t off, len;
        if (uint64_t(p) + 8 > ar.patch_size) { *why = std::string(ar.name) + ": broken patches"; return false; }
        std::memcpy(&off, ar.patch + p, 4); std::memcpy(&len, ar.patch + p + 4, 4);
        if (uint64_t(p) + 8 + len > ar.patch_size || uint64_t(off) + len > o.size) { *why = std::string(ar.name) + ": broken patches"; return false; }
        std::memcpy(data.data() + o.at + off, ar.patch + p + 8, len);
        p += 8 + len;
      }
    }
    std::vector<uint8_t> file(ar.header, ar.header + ar.header_size);
    for (uint32_t i = 0; i < ar.pointer_count; ++i) {
      const Pointer& ptr = ar.pointers[i];
      if (uint64_t(ptr.at) + 4 > data.size()) { *why = std::string(ar.name) + ": a broken pointer table"; return false; }
      for (int b = 0; b < 4; ++b) data[ptr.at + b] = uint8_t(ptr.value >> (24 - 8 * b));   // big-endian, as on the disc
    }
    file.insert(file.end(), data.begin(), data.end());
    for (uint32_t i = 0; i < ar.pointer_count; ++i)
      for (int b = 0; b < 4; ++b) file.push_back(uint8_t(ar.pointers[i].at >> (24 - 8 * b)));
    file.insert(file.end(), ar.symbols, ar.symbols + ar.symbols_size);
    if (sha1(file) != ar.sha1) { *why = std::string(ar.name) + " came out different from TM-CE's"; return false; }
    out.push_back({ar.name, std::move(file)});
  }
  result = std::move(out);
  return true;
}

}  // namespace host_training_ce

#include "training_ce_assets.h"   // generated: tools/training_ce/embed_assets.py
namespace host_training_ce {
namespace {
constexpr size_t kCount = sizeof training_ce_gen::kArchives / sizeof training_ce_gen::kArchives[0];
uint64_t archive_size(const Archive& a) {
  return uint64_t(a.header_size) + a.data_size + uint64_t(a.pointer_count) * 4 + a.symbols_size;
}
std::string stamp_text() {
  std::ostringstream s;
  for (const Archive& a : training_ce_gen::kArchives) s << a.name << ' ' << archive_size(a) << ' ' << a.sha1 << '\n';
  return s.str();
}
}  // namespace

bool build(const ReadDiscFile& read, const Sha1& sha1, std::vector<File>& out, std::string* why) {
  using namespace training_ce_gen;
  return build_from(kArchives, kCount, kDiscFiles, sizeof kDiscFiles / sizeof kDiscFiles[0], read, sha1, out, why);
}

std::vector<std::string> file_names() {
  std::vector<std::string> names;
  for (const Archive& a : training_ce_gen::kArchives) names.push_back(a.name);
  return names;
}

bool ensure(const std::filesystem::path& dir, const ReadDiscFile& read, const Sha1& sha1, bool* built, std::string* why) {
  *built = false;
  std::error_code ec;
  const std::string want = stamp_text();
  {
    std::ifstream f(dir / "built.txt", std::ios::binary);
    std::ostringstream have;
    have << f.rdbuf();
    bool whole = f && have.str() == want;
    for (size_t i = 0; whole && i < kCount; ++i) {
      const Archive& a = training_ce_gen::kArchives[i];
      whole = std::filesystem::file_size(dir / a.name, ec) == archive_size(a) && !ec;
    }
    if (whole) return true;
  }
  std::vector<File> files;
  if (!build(read, sha1, files, why)) return false;
  std::filesystem::create_directories(dir, ec);
  std::filesystem::remove(dir / "built.txt", ec);   // not whole until the stamp is back
  for (const File& file : files) {
    std::ofstream f(dir / file.name, std::ios::binary | std::ios::trunc);
    f.write((const char*)file.data.data(), (std::streamsize)file.data.size());
    if (!f.flush()) { *why = "cannot write " + (dir / file.name).string(); return false; }
  }
  std::ofstream stamp(dir / "built.txt", std::ios::binary | std::ios::trunc);
  stamp << want;
  if (!stamp.flush()) { *why = "cannot write " + (dir / "built.txt").string(); return false; }
  *built = true;
  return true;
}
}  // namespace host_training_ce
