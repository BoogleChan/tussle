// SPDX-License-Identifier: GPL-3.0-or-later
#include "updater.h"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#include "update_files.h"
#include "yg_http.h"
#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace online::update {
namespace fs = std::filesystem;
namespace {

// The newest release that isn't a draft or a pre-release. GitHub sends a renamed repository's old address on to the new one.
constexpr const char* kReleases = "https://github.com/BoogleChan/tussle/releases/latest/download/";
constexpr uint64_t kPiece = 2u << 20;   // one request: small enough that a game never waits long for the line

std::mutex g_mx;
Status g_status;
std::atomic<bool> g_stop{false};
int g_build = 0;

void set_status(State state, const Release& r, uint64_t done, uint64_t total) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_status.state = state; g_status.build = r.build; g_status.version = r.version;
  g_status.done = done; g_status.total = total;
}

std::vector<uint8_t> read_all(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// One file's packed bytes out of the zip on the server, in pieces, going on from what an earlier look left.
bool download(const fs::path& program, const std::string& url, const File& f, const std::function<bool()>& stop,
              const std::function<void(uint64_t)>& got, std::string& why) {
  std::error_code ec;
  const fs::path part = program / "update" / "files" / (f.sha + ".part");
  fs::create_directories(part.parent_path(), ec);
  uint64_t have = fs::file_size(part, ec);
  if (ec) have = 0;
  if (have > f.packed) { fs::remove(part, ec); have = 0; }
  got(have);
  while (have < f.packed) {
    if (stop()) { why = "stopped"; return false; }
    const uint64_t n = std::min(kPiece, f.packed - have);
    const auto r = yg::http::fetch_file(url, {"Range: bytes=" + std::to_string(f.at + have) + "-" + std::to_string(f.at + have + n - 1)}, (size_t)n);
    if (r.status != 206 || r.body.size() != n) { why = r.status ? "the server answered " + std::to_string(r.status) : r.error; return false; }
    {
      std::ofstream o(part, std::ios::binary | std::ios::app);
      o.write(r.body.data(), (std::streamsize)r.body.size());
      o.flush();
      if (!o) { why = "the folder can't be written"; return false; }
    }
    have += n;
    got(n);
  }
  const bool ok = keep_file(program, f, read_all(part));
  fs::remove(part, ec);
  if (!ok) why = f.path + " did not arrive as it was published";
  return ok;
}

#ifdef _WIN32
fs::path program_file() {
  wchar_t name[MAX_PATH * 4] = {};
  const DWORD n = GetModuleFileNameW(nullptr, name, (DWORD)(sizeof name / sizeof name[0]));
  return n && n < sizeof name / sizeof name[0] ? fs::path(name) : fs::path();
}

// Another copy of the program from this folder (a second window, or the one that is just closing) must not have its files
// changed under it. A copy that ends within two seconds doesn't count: a restart from the launcher's own menus.
bool alone(const fs::path& self) {
  for (int tries = 0;; ++tries) {
    bool other = false;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL more = Process32FirstW(snap, &e); more && !other; more = Process32NextW(snap, &e)) {
      if (e.th32ProcessID == GetCurrentProcessId() || _wcsicmp(e.szExeFile, self.filename().c_str()) != 0) continue;
      const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
      if (!p) { other = true; break; }
      wchar_t name[MAX_PATH * 4] = {};
      DWORD n = (DWORD)(sizeof name / sizeof name[0]);
      other = !QueryFullProcessImageNameW(p, 0, name, &n) || _wcsicmp(name, self.c_str()) == 0;
      CloseHandle(p);
    }
    CloseHandle(snap);
    if (!other) return true;
    if (tries >= 20) return false;
    Sleep(100);
  }
}
#endif

}  // namespace

Status status() { std::lock_guard<std::mutex> lock(g_mx); return g_status; }

bool look(const fs::path& program, int build, const std::string& releases, const std::function<bool()>& stop,
          const std::function<void(const std::string&)>& log) {
  const auto reply = yg::http::request("GET", releases + "update.json", {}, "");
  if (reply.status == 404) return false;   // no release yet
  if (reply.status != 200) { log("update: no answer about a new release (" + (reply.status ? std::to_string(reply.status) : reply.error) + ")"); return false; }
  Release r;
  std::string why;
  if (!parse_release(reply.body, r, &why)) { log("update: the release's list is not usable: " + why); return false; }
  if (r.build <= build || r.build == skipped_build(program)) return false;
  if (ready_build(program) == r.build) { set_status(State::Ready, r, 0, 0); return true; }

  const std::vector<File> changed = changed_files(program, r);
  std::vector<File> need;
  std::set<std::string> seen, keep;
  uint64_t total = 0, plain = 0, done = 0;
  for (const File& f : changed) {
    keep.insert(f.sha);
    if (!seen.insert(f.sha).second || have_file(program, f)) continue;
    need.push_back(f);
    total += f.packed; plain += f.size;
  }
  std::error_code ec;
  // What an older release left there is of no use to this one.
  for (fs::directory_iterator it(program / "update" / "files", ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code gone;
    if (!keep.count(it->path().stem().string())) fs::remove(it->path(), gone);
  }
  const fs::space_info space = fs::space(program, ec);
  if (!ec && space.available < total + plain + (64u << 20)) {
    log("update: build " + std::to_string(r.build) + " needs " + std::to_string((total + plain) >> 20) + " MB, more than the drive has free");
    set_status(State::Failed, r, 0, total);
    return false;
  }
  log("update: build " + std::to_string(r.build) + " is out: " + std::to_string(need.size()) + " files, " + std::to_string(total >> 10) + " KB to download");
  set_status(State::Downloading, r, 0, total);
  for (const File& f : need) {
    const bool ok = !stop() && download(program, releases + r.zip, f, stop, [&](uint64_t n) { done += n; set_status(State::Downloading, r, done, total); }, why);
    if (ok) continue;
    if (stop()) { log("update: the download goes on the next time the launcher is open"); return false; }
    log("update: " + why);
    set_status(State::Failed, r, done, total);
    return false;
  }
  if (!set_ready(program, r, reply.body)) { log("update: the download could not be kept"); set_status(State::Failed, r, done, total); return false; }
  log("update: build " + std::to_string(r.build) + " is ready; it goes in at the next start");
  set_status(State::Ready, r, done, total);
  return true;
}

#ifdef _WIN32
}  // namespace online::update
namespace host { void log(const char* fmt, ...); void log_flush(); }
namespace online::update {
namespace { void say(const std::string& s) { host::log("%s", s.c_str()); } }

bool at_start(int build) {
  g_build = build;
  const fs::path self = program_file();
  std::error_code ec;
  if (build <= 0 || self.empty() || !fs::exists(self.parent_path() / "update", ec)) return false;   // nothing waits: no time spent
  if (begin(self.parent_path(), build, alone(self), say) != Start::Restart) return false;
  host::log_flush();
  std::wstring line = GetCommandLineW();
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(self.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    host::log("update: the program could not be started again (error %lu); start it yourself", GetLastError());
    host::log_flush();
    MessageBoxW(nullptr, L"The game was updated. Please start it again.", L"Melee", MB_OK | MB_ICONINFORMATION);
    return true;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
}

void launcher_opened(bool look_for_one) {
  if (g_build <= 0) return;
  g_stop = false;
  std::thread([look_for_one, build = g_build] {
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   // the disc and the processor for the launcher first
    const fs::path program = program_file().parent_path();
    for (int i = 0; i < 50 && !g_stop; ++i) Sleep(100);   // the launcher has drawn and answered for a while: this version works
    confirm(program, build);
    if (!look_for_one || g_stop) return;
    const HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\slippi-crt-recomp-update");   // two windows, one download
    if (!one || WaitForSingleObject(one, 0) == WAIT_TIMEOUT) { if (one) CloseHandle(one); return; }
    try { look(program, build, kReleases, [] { return g_stop.load(); }, say); }
    catch (const std::exception& e) { say(std::string("update: ") + e.what()); }
    ReleaseMutex(one);
    CloseHandle(one);
  }).detach();
}

void launcher_closed() {
  g_stop = true;
  if (g_build > 0) confirm(program_file().parent_path(), g_build);   // got through the launcher: also a session shorter than that
}
#endif

}  // namespace online::update
