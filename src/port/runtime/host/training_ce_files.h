// Training CE's art files (TM-CE's eventMenu, lab, labCSS, wavedash), built from the player's own disc.
// TM-CE's own bytes are compiled in (src/sourceport/game/training_ce/assets, through
// tools/training_ce/embed_assets.py); every piece TM-CE copied from Melee is read from the disc and
// checked against its SHA-1. The result is byte for byte TM-CE's file, and nothing of Melee's is shipped.
// They are built once, beside the disc's extracted files (DiscFiles\training_ce\, host.cpp: right after
// the extraction, or on the first start of a build that has them), and the Source Port serves them to the
// game as TCE/<name> (source_host.cpp load_training_ce_files).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace host_training_ce {

// One object of an archive's data section: TM-CE's own (own >= 0, its offset in the own bytes) or
// `size` bytes of a disc file at `from`, then `patch_count` changes from the patch bytes.
struct Object {
  uint32_t at, size;
  int32_t own;
  uint16_t disc;
  uint32_t from;
  const char* sha1;
  uint32_t patch_first, patch_count;
};
struct Pointer { uint32_t at, value; };
struct Archive {
  const char* name;
  const uint8_t* header; uint32_t header_size;
  uint32_t data_size;
  const Object* objects; uint32_t object_count;
  const Pointer* pointers; uint32_t pointer_count;
  const uint8_t* symbols; uint32_t symbols_size;
  const uint8_t* own; uint32_t own_size;
  const uint8_t* patch; uint32_t patch_size;
  const char* sha1;
};

struct File { std::string name; std::vector<uint8_t> data; };

// Reads `size` bytes at `offset` of a disc file named like "GmPause.dat"; false when the disc has no
// such file or it is too short. Only the copied pieces are read (about 50 KB in all), not whole files.
using ReadDiscFile = std::function<bool(const std::string& name, uint32_t offset, uint32_t size, std::vector<uint8_t>& out)>;
using Sha1 = std::function<std::string(const std::vector<uint8_t>&)>;

// Builds every archive. False, with the reason, when a disc file is missing or not the one TM-CE's
// copy came from (a disc other than Melee NTSC 1.02); then none is built.
bool build(const ReadDiscFile& read, const Sha1& sha1, std::vector<File>& out, std::string* why);
// Makes sure `dir` (DiscFiles\training_ce) holds this build's files: when its stamp (built.txt: each
// file's name, size and SHA-1) is this build's and every file is there at its size, nothing is done;
// otherwise the files are built from the disc and written, the stamp last. True when they are there.
bool ensure(const std::filesystem::path& dir, const ReadDiscFile& read, const Sha1& sha1, bool* built, std::string* why);
// The files' names (eventMenu.dat, lab.dat, labCSS.dat, wavedash.dat).
std::vector<std::string> file_names();
// The same from explicit tables (the test's entry).
bool build_from(const Archive* archives, size_t archive_count, const char* const* disc_files, size_t disc_count,
                const ReadDiscFile& read, const Sha1& sha1, std::vector<File>& out, std::string* why);

}  // namespace host_training_ce
