// The disc's files, extracted once from the player's own disc image into the game's folder
// (DiscFiles\sys\..., DiscFiles\files\..., as Dolphin lays out an extracted disc) and read from there.
// Every game read goes through host::disc_read at the disc's own offsets: this maps an offset to the
// file that holds it, so the game reads exactly the bytes it would read from the image. Bytes no file
// covers (the image's padding) still come from the image.
// The copy is the player's: made on their PC from their disc, never shipped or committed.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace host::disc_files {

struct Entry {
  uint32_t start = 0, size = 0;   // where it is on the disc
  std::wstring path;              // in the folder: sys\main.dol, files\audio\...
  bool movie = false;             // .mth/.thp: played from the menus only, not warmed at boot
};

// Reads the disc image (offset, destination, size); false when it cannot.
using Read = std::function<bool(uint64_t offset, void* dst, uint32_t size)>;
// Bytes done, bytes in all.
using Progress = std::function<void(uint64_t done, uint64_t total)>;

// The disc's layout from its header and file table: the system areas (boot.bin, bi2.bin,
// apploader.img, main.dol, fst.bin) and every file. Sorted by start. False on a disc it cannot lay
// out safely (overlapping files, a name that is not a plain file name, past the image's end).
bool layout(const Read& read, uint64_t image_size, std::vector<Entry>& out, std::string* why);
uint64_t layout_hash(const std::vector<Entry>& entries);

class Copy {
 public:
  Copy() = default;
  Copy(const Copy&) = delete;
  Copy& operator=(const Copy&) = delete;
  ~Copy();

  // Uses the copy in `dir` when its manifest names this image (size, time, layout) and every file
  // is there at its size.
  bool open(const std::filesystem::path& dir, uint64_t image_size, uint64_t image_time,
            const std::vector<Entry>& entries, std::string* why);
  // Extracts every entry (movies too) from the image into `dir`, the manifest last, then opens it.
  bool extract(const std::filesystem::path& dir, uint64_t image_size, uint64_t image_time,
               const std::vector<Entry>& entries, const Read& image, const Progress& progress, std::string* why);
  // The disc's bytes at `offset`: from the files, and from `gaps` (the image) where no file is.
  // Not thread-safe (host::disc_read calls it under its lock).
  bool read(uint64_t offset, void* dst, uint32_t size, const Read& gaps);
  // Reads every file but the movies once, so Windows' file cache holds them. Its own handles: safe
  // beside read(). Returns the bytes read.
  uint64_t warm(const Progress& progress) const;
  bool active() const { return !extents_.empty(); }

 private:
  void close();
  std::filesystem::path dir_;
  std::vector<Entry> extents_;    // sorted by start, sizes above 0
  std::vector<void*> handles_;    // HANDLEs, opened on the first read of each
};

}  // namespace host::disc_files
