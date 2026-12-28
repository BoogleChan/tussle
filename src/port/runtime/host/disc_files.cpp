// SPDX-License-Identifier: GPL-2.0-or-later
#include "disc_files.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace host::disc_files {
namespace {

constexpr const char* kManifestHead = "slippi-crt-recomp disc files 1";
constexpr const wchar_t* kManifest = L"manifest.txt";

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

bool fail(std::string* why, const std::string& text) { if (why) *why = text; return false; }

// A plain file or folder name: no separators, no drive letters, nothing that climbs out of the folder.
bool plain_name(const std::string& name) {
  if (name.empty() || name == "." || name == "..") return false;
  for (unsigned char c : name)
    if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
  return name.back() != ' ' && name.back() != '.';
}

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }   // the FST's names are bytes (ASCII on retail Melee)

bool ends_with(const std::wstring& s, const wchar_t* tail) {
  const size_t n = wcslen(tail);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; ++i) if (towlower(s[s.size() - n + i]) != tail[i]) return false;
  return true;
}

bool file_size_is(const std::filesystem::path& path, uint64_t size) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return false;
  if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
  return ((uint64_t)data.nFileSizeHigh << 32 | data.nFileSizeLow) == size;
}

std::string manifest_text(uint64_t image_size, uint64_t image_time, const std::vector<Entry>& entries) {
  std::ostringstream out;
  out << kManifestHead << "\nimage_size " << image_size << "\nimage_time " << image_time
      << "\nlayout " << layout_hash(entries) << "\nentries " << entries.size() << "\n";
  return out.str();
}

}  // namespace

bool layout(const Read& read, uint64_t image_size, std::vector<Entry>& out, std::string* why) {
  out.clear();
  uint8_t header[0x440];
  if (!read(0, header, sizeof header)) return fail(why, "cannot read the disc header");
  const uint32_t dol = be32(header + 0x420), fst = be32(header + 0x424), fst_size = be32(header + 0x428);
  uint8_t apploader[0x20];
  if (!read(0x2440, apploader, sizeof apploader)) return fail(why, "cannot read the apploader header");
  const uint64_t apploader_size = 0x20ull + be32(apploader + 0x14) + be32(apploader + 0x18);
  uint8_t dol_header[0x100];
  if (!read(dol, dol_header, sizeof dol_header)) return fail(why, "cannot read the main.dol header");
  uint64_t dol_size = sizeof dol_header;
  for (int i = 0; i < 18; ++i) {   // 7 text and 11 data sections: offsets from 0x00, sizes from 0x90
    const uint32_t offset = be32(dol_header + i * 4), size = be32(dol_header + 0x90 + i * 4);
    if (offset && size) dol_size = std::max<uint64_t>(dol_size, (uint64_t)offset + size);
  }
  if (apploader_size > 0x1000000 || dol_size > 0x2000000 || fst_size < 12 || fst_size > 0x1000000)
    return fail(why, "the disc's system areas have sizes no GameCube disc has");
  out.push_back({0, 0x440, L"sys\\boot.bin", false});
  out.push_back({0x440, 0x2000, L"sys\\bi2.bin", false});
  out.push_back({0x2440, (uint32_t)apploader_size, L"sys\\apploader.img", false});
  out.push_back({dol, (uint32_t)dol_size, L"sys\\main.dol", false});
  out.push_back({fst, fst_size, L"sys\\fst.bin", false});

  std::vector<uint8_t> table(fst_size);
  if (!read(fst, table.data(), fst_size)) return fail(why, "cannot read the file table");
  const uint32_t count = be32(table.data() + 8);
  const uint64_t strings = (uint64_t)count * 12;
  if (count < 1 || strings > fst_size) return fail(why, "the file table is malformed");
  std::vector<std::pair<uint32_t, std::wstring>> folders;   // (index past the folder's last entry, its path)
  for (uint32_t i = 1; i < count; ++i) {
    while (!folders.empty() && i >= folders.back().first) folders.pop_back();
    const uint8_t* e = table.data() + (size_t)i * 12;
    const uint64_t name_at = strings + ((uint32_t)e[1] << 16 | (uint32_t)e[2] << 8 | e[3]);
    if (name_at >= fst_size) return fail(why, "a file name is outside the file table");
    const char* name_begin = (const char*)table.data() + name_at;
    const void* name_end = std::memchr(name_begin, 0, fst_size - name_at);
    if (!name_end) return fail(why, "a file name runs off the file table");
    const std::string name(name_begin, (const char*)name_end);
    if (!plain_name(name)) return fail(why, "the disc has a file name that cannot be a file here: " + name);
    const std::wstring path = (folders.empty() ? std::wstring(L"files") : folders.back().second) + L"\\" + widen(name);
    if (e[0]) {   // a folder: its entries run to index `next`
      const uint32_t next = be32(e + 8);
      if (next <= i || next > count) return fail(why, "a folder in the file table is malformed");
      folders.emplace_back(next, path);
      continue;
    }
    Entry file{be32(e + 4), be32(e + 8), path, false};
    file.movie = ends_with(path, L".mth") || ends_with(path, L".thp");
    out.push_back(std::move(file));
  }
  for (const Entry& e : out)
    if ((uint64_t)e.start + e.size > image_size) return fail(why, "a file runs past the image's end");
  std::stable_sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.start < b.start; });
  const Entry* last = nullptr;
  for (const Entry& e : out) {
    if (!e.size) continue;
    if (last && e.start < (uint64_t)last->start + last->size) return fail(why, "two files share bytes on the disc");
    last = &e;
  }
  return true;
}

uint64_t layout_hash(const std::vector<Entry>& entries) {
  uint64_t h = 1469598103934665603ull;   // FNV-1a
  auto mix = [&](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) { h ^= ((const uint8_t*)p)[i]; h *= 1099511628211ull; } };
  for (const Entry& e : entries) {
    mix(&e.start, sizeof e.start); mix(&e.size, sizeof e.size);
    mix(e.path.data(), e.path.size() * sizeof(wchar_t));
  }
  return h;
}

Copy::~Copy() { close(); }

void Copy::close() {
  for (void* h : handles_) if (h && h != INVALID_HANDLE_VALUE) CloseHandle((HANDLE)h);
  handles_.clear();
  extents_.clear();
}

bool Copy::open(const std::filesystem::path& dir, uint64_t image_size, uint64_t image_time,
                const std::vector<Entry>& entries, std::string* why) {
  close();
  std::ifstream file(dir / kManifest, std::ios::binary);
  if (!file) return fail(why, "not extracted yet");
  std::stringstream text; text << file.rdbuf();
  if (text.str() != manifest_text(image_size, image_time, entries)) return fail(why, "extracted from another disc image, or an older copy");
  for (const Entry& e : entries)
    if (!file_size_is(dir / e.path, e.size)) return fail(why, "a file is missing or changed size");
  dir_ = dir;
  for (const Entry& e : entries) if (e.size) extents_.push_back(e);
  handles_.assign(extents_.size(), nullptr);
  return true;
}

bool Copy::extract(const std::filesystem::path& dir, uint64_t image_size, uint64_t image_time,
                   const std::vector<Entry>& entries, const Read& image, const Progress& progress, std::string* why) {
  close();
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return fail(why, "cannot make the folder (" + ec.message() + ")");
  std::filesystem::remove(dir / kManifest, ec);   // the copy is not whole until the manifest is back
  uint64_t total = 0;
  for (const Entry& e : entries) total += e.size;
  ULARGE_INTEGER free_bytes{};
  if (GetDiskFreeSpaceExW(dir.c_str(), &free_bytes, nullptr, nullptr) && free_bytes.QuadPart < total + (64ull << 20))
    return fail(why, "not enough free space (" + std::to_string(total >> 20) + " MB needed)");
  std::vector<uint8_t> chunk(4u << 20);
  uint64_t done = 0;
  for (const Entry& e : entries) {
    const std::filesystem::path path = dir / e.path;
    std::filesystem::create_directories(path.parent_path(), ec);
    HANDLE out = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (out == INVALID_HANDLE_VALUE) return fail(why, "cannot write " + path.u8string());
    bool ok = true;
    for (uint32_t at = 0; ok && at < e.size;) {
      const uint32_t n = std::min<uint32_t>((uint32_t)chunk.size(), e.size - at);
      DWORD wrote = 0;
      ok = image((uint64_t)e.start + at, chunk.data(), n) && WriteFile(out, chunk.data(), n, &wrote, nullptr) && wrote == n;
      at += n; done += n;
      if (progress) progress(done, total);
    }
    CloseHandle(out);
    if (!ok) return fail(why, "cannot copy " + path.u8string());
  }
  {
    std::ofstream manifest(dir / kManifest, std::ios::binary | std::ios::trunc);
    manifest << manifest_text(image_size, image_time, entries);
    if (!manifest.flush()) return fail(why, "cannot write the manifest");
  }
  return open(dir, image_size, image_time, entries, why);
}

bool Copy::read(uint64_t offset, void* dst, uint32_t size, const Read& gaps) {
  auto* out = (uint8_t*)dst;
  while (size) {
    // The last extent starting at or before `offset`.
    auto it = std::upper_bound(extents_.begin(), extents_.end(), offset, [](uint64_t at, const Entry& e) { return at < e.start; });
    const Entry* e = it == extents_.begin() ? nullptr : &*(it - 1);
    if (e && offset < (uint64_t)e->start + e->size) {
      const size_t index = (size_t)(e - extents_.data());
      HANDLE& h = (HANDLE&)handles_[index];
      if (!h) {
        h = CreateFileW((dir_ / e->path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
      }
      const uint32_t n = (uint32_t)std::min<uint64_t>(size, (uint64_t)e->start + e->size - offset);
      bool ok = false;
      if (h != INVALID_HANDLE_VALUE) {
        OVERLAPPED at{};
        const uint64_t in_file = offset - e->start;
        at.Offset = (DWORD)in_file; at.OffsetHigh = (DWORD)(in_file >> 32);
        DWORD got = 0;
        ok = ReadFile(h, out, n, &got, &at) && got == n;
      }
      if (!ok && !gaps(offset, out, n)) return false;   // a file gone since the start: the image still has it
      offset += n; out += n; size -= n;
    } else {
      const uint64_t next = it == extents_.end() ? offset + size : it->start;
      const uint32_t n = (uint32_t)std::min<uint64_t>(size, next - offset);
      if (!gaps(offset, out, n)) return false;
      offset += n; out += n; size -= n;
    }
  }
  return true;
}

uint64_t Copy::warm(const Progress& progress) const {
  uint64_t total = 0, done = 0;
  for (const Entry& e : extents_) if (!e.movie) total += e.size;
  std::vector<uint8_t> chunk(4u << 20);
  for (const Entry& e : extents_) {
    if (e.movie) continue;
    HANDLE h = CreateFileW((dir_ / e.path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) continue;
    for (DWORD got = 0; ReadFile(h, chunk.data(), (DWORD)chunk.size(), &got, nullptr) && got;) {
      done += got;
      if (progress) progress(done, total);
    }
    CloseHandle(h);
  }
  return done;
}

}  // namespace host::disc_files
