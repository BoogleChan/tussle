// The updater's files: what a release holds (update.json, made by tools/make_update.py), which of them differ here,
// and swapping them in as one step that can be undone. No network and no Windows calls: tests/updater_test.cpp runs it.
//
// Beside the program, in update\:
//   files\<sha-256>   downloaded and checked; files\<sha-256>.part: still packed, being downloaded
//   ready.json        the release's update.json, written once every file it needs is in files\: put in at the next start
//   old\...           the files that were replaced, until the new version has run
//   undo.json         what was replaced; as long as it exists the old version can be put back
//   skip.txt          a build that was put back: never tried again
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace online::update {

struct File {
  std::string path;       // from the program's folder, with '/'
  std::string sha;        // of the file itself, lower-case hex
  uint64_t size = 0;
  uint64_t at = 0;        // where its packed bytes are in the zip
  uint64_t packed = 0;
  bool deflated = false;  // else stored as it is
};

struct Release {
  int build = 0;
  std::string version;            // "0.9.201"
  std::string zip;                // the zip's name in the release
  std::vector<File> files;
};

using Log = std::function<void(const std::string&)>;

// A path an update may write: inside the program's folder, and never one of the player's own files.
bool path_allowed(const std::string& path);
bool parse_release(const std::string& json, Release& out, std::string* why = nullptr);
std::string sha_of(const std::filesystem::path& file);   // "" when it can't be read

// The release's files that are missing here or differ.
std::vector<File> changed_files(const std::filesystem::path& program, const Release& r);
bool have_file(const std::filesystem::path& program, const File& f);
// A file's packed bytes, unpacked, checked against its size and SHA-256, and kept in files\.
bool keep_file(const std::filesystem::path& program, const File& f, const std::vector<uint8_t>& packed);
// Every changed file is there: the next start puts the release in.
bool set_ready(const std::filesystem::path& program, const Release& r, const std::string& json);
int skipped_build(const std::filesystem::path& program);
int ready_build(const std::filesystem::path& program);   // 0: none

enum class Start { GoOn, Restart };   // Restart: the program's own file was changed, start it again
// Once at the start, before anything of the program's folder is in use: finishes or undoes what was begun, and puts a
// ready release in. `alone`: no other copy of the program runs from this folder (else nothing is changed).
Start begin(const std::filesystem::path& program, int build, bool alone, const Log& log);
// The version that runs now works: the old files go.
void confirm(const std::filesystem::path& program, int build);

}  // namespace online::update
