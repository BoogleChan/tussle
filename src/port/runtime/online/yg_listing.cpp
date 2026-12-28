// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_listing.h"
#include <chrono>
#include <cstdlib>
#include <mutex>
#include "yg_env.h"
#include "yg_http.h"

namespace online::yg::listing {
namespace {
std::string unescaped(const std::string& page) {
  std::string b;
  b.reserve(page.size());
  for (char c : page) if (c != '\\') b += c;
  return b;
}
}  // namespace

std::vector<Record> records(const std::string& page) {
  const std::string b = unescaped(page);
  std::vector<Record> out;
  static const std::string kId = "\"buildId\":\"", kVersion = "\",\"version\":\"", kPlatform = "\",\"platform\":\"";
  for (size_t at = b.find(kId); at != std::string::npos; at = b.find(kId, at + kId.size())) {
    const size_t id = at + kId.size();   // a 36-character id
    if (id + 36 + kVersion.size() > b.size()) break;
    if (b.compare(id + 36, kVersion.size(), kVersion) != 0) continue;
    const size_t v = id + 36 + kVersion.size(), v_end = b.find('"', v);
    if (v_end == std::string::npos || v_end - v > 48 || b.compare(v_end, kPlatform.size(), kPlatform) != 0) continue;
    const size_t p = v_end + kPlatform.size(), p_end = b.find('"', p);
    if (p_end == std::string::npos || p_end - p > 16) continue;
    out.push_back({b.substr(id, 36), b.substr(v, v_end - v), b.substr(p, p_end - p)});
  }
  return out;
}

std::string native_build(const std::string& page, const std::string& version, const char* platform) {
  const std::vector<Record> all = records(page);
  // The exact release first; else a suffixed record of it ("1.0.95-online-test.3"), but never a "-test." one.
  std::string exact, suffixed;
  for (const Record& r : all) {
    if (r.platform != platform) continue;
    if (r.version == version) exact = r.id;
    else if (r.version.rfind(version + "-", 0) == 0 && r.version.rfind(version + "-test.", 0) != 0) suffixed = r.id;
  }
  if (!exact.empty()) return exact;
  if (!suffixed.empty() || version.empty()) return suffixed;
  // Since 11-23 the page numbers YouGame's native builds ("103") and names only its current release: as the
  // game's version ("version":"v1.0.34"), or, before 11-27, as "latest":{..."title":"Melee Unlocked 1.0.19"}.
  // When that release is ours, the platform's highest numbered build is its record. Any other release: none.
  const std::string b = unescaped(page);
  bool current = b.find("\"version\":\"v" + version + "\"") != std::string::npos;
  if (!current) {
    static const std::string kLatest = "\"latest\":{", kTitle = "\"title\":\"Melee Unlocked ";
    const size_t latest = b.find(kLatest);
    if (latest != std::string::npos) {
      const size_t close = b.find('}', latest), title = b.find(kTitle, latest);
      if (title != std::string::npos && (close == std::string::npos || title < close)) {
        const size_t v = title + kTitle.size(), v_end = b.find('"', v);
        current = v_end != std::string::npos && b.compare(v, v_end - v, version) == 0;
      }
    }
  }
  if (!current) return {};
  long best = -1;
  std::string found;
  for (const Record& r : all) {
    if (r.platform != platform || r.version.empty() || r.version.size() > 9 ||
        r.version.find_first_not_of("0123456789") != std::string::npos)
      continue;
    const long n = std::atol(r.version.c_str());
    if (n > best) { best = n; found = r.id; }
  }
  return found;
}

bool newer(const std::string& a, const std::string& b) {
  size_t i = 0, j = 0;
  while (i < a.size() || j < b.size()) {
    long x = 0, y = 0;
    while (i < a.size() && a[i] >= '0' && a[i] <= '9') x = x * 10 + (a[i++] - '0');
    while (j < b.size() && b[j] >= '0' && b[j] <= '9') y = y * 10 + (b[j++] - '0');
    if (x != y) return x > y;
    if (i < a.size()) ++i;   // the dot
    if (j < b.size()) ++j;
  }
  return false;
}

namespace {
bool dotted3(const std::string& v) {
  int dots = 0;
  if (v.empty() || v.size() > 24 || v.front() == '.' || v.back() == '.') return false;
  for (size_t k = 0; k < v.size(); ++k) {
    if (v[k] == '.') { if (v[k - 1] == '.') return false; ++dots; }
    else if (v[k] < '0' || v[k] > '9') return false;
  }
  return dots == 2;
}
}  // namespace

std::string current_release(const std::string& page) {
  std::string best;
  auto take = [&](const std::string& v) { if (dotted3(v) && (best.empty() || newer(v, best))) best = v; };
  for (const Record& r : records(page)) take(r.version);
  const std::string b = unescaped(page);
  static const std::string kVer = "\"version\":\"v";
  for (size_t at = b.find(kVer); at != std::string::npos; at = b.find(kVer, at + kVer.size())) {
    const size_t v = at + kVer.size(), end = b.find('"', v);
    if (end != std::string::npos && end - v <= 24) take(b.substr(v, end - v));
  }
  return best;
}

Result fetch() {
  static std::mutex mx;
  static Result cached;
  static std::string cached_site;
  static std::chrono::steady_clock::time_point cached_at{};
  const std::string site = env::site();
  {
    std::lock_guard<std::mutex> lock(mx);
    if (cached.read && cached_site == site && std::chrono::steady_clock::now() - cached_at < std::chrono::minutes(1)) return cached;
  }
  Result r;
  const http::Reply page = http::request("GET", site + "/g/" + std::string(env::kSlug), {"Accept: text/html"}, "", 8000);
  if (page.status == 200) {
    r.read = true;
    r.release = current_release(page.body);
#ifdef _WIN32
    r.native_build = r.release.empty() ? std::string() : native_build(page.body, r.release, "windows");
#else
    r.native_build = r.release.empty() ? std::string() : native_build(page.body, r.release, "linux");
#endif
  } else {
    r.error = page.status ? "YouGame answered " + std::to_string(page.status) : page.error;
  }
  std::lock_guard<std::mutex> lock(mx);
  if (r.read || cached_site != site) { cached = r; cached_site = site; cached_at = std::chrono::steady_clock::now(); }
  return r.read ? r : cached.read ? cached : r;
}

}  // namespace online::yg::listing
