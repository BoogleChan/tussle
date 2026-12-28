// Cosmetics, module nucleus_net: see nucleus_net.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "nucleus_net.h"

#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "downloads.h"

namespace cosmetics::nucleus::net {
namespace {

using Clock = std::chrono::steady_clock;
constexpr size_t kAnswerMost = 2 * 1024 * 1024, kPictureMost = 3 * 1024 * 1024, kPicturesMost = 600;

struct List {
  Cards known;
  std::string next;                   // the cursor of the page after the last read
  bool asking = false;
  Clock::time_point read{};           // when its first page came
};
struct CountsOf { Counts known; bool asking = false; Clock::time_point read{}; };
struct Picture { std::shared_ptr<const std::vector<uint8_t>> bytes; bool asking = false, failed = false; };

std::mutex g_mutex;
std::condition_variable g_wake, g_idle;
std::deque<std::function<void()>> g_jobs;
std::thread g_worker;
bool g_running = false, g_busy = false;
Transport g_transport;
std::string g_agent;
DiscFile g_disc;
std::map<std::string, List> g_lists;          // by the request without its cursor
std::map<int, CountsOf> g_counts;
std::map<std::string, Picture> g_pictures;
std::map<std::string, Download> g_downloads;  // by SHA-256

void work() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock<std::mutex> lock(g_mutex);
      g_busy = false;
      g_idle.notify_all();
      g_wake.wait(lock, [] { return !g_running || !g_jobs.empty(); });
      if (!g_running) return;
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
      g_busy = true;
    }
    job();
  }
}
// With g_mutex held.
void post(std::function<void()> job, bool first = false) {
  if (!g_running) return;
  if (first) g_jobs.push_front(std::move(job)); else g_jobs.push_back(std::move(job));
  g_wake.notify_one();
}
Reply get(const std::string& url, size_t most) {
  Transport t;
  std::string agent;
  { std::lock_guard<std::mutex> lock(g_mutex); t = g_transport; agent = g_agent; }
  Reply r;
  if (!t || !own_address(url)) { r.error = "not an address of the site's"; return r; }
  r = t(url, {"User-Agent: " + agent, "Accept: */*"}, most);
  if (r.status == 0 && r.error.empty()) r.error = "no answer";
  return r;
}
std::string trouble(const Reply& r) {
  if (r.status == 0) return "Can't reach SSBM Nucleus.";
  if (r.status == 429 || r.status >= 500) return "SSBM Nucleus is busy. Try again in a little while.";
  return "SSBM Nucleus answered " + std::to_string(r.status) + ".";
}
std::string key_of(Ask a) { a.cursor.clear(); a.limit = kPageMost; return cards_url(a); }
bool stale(Clock::time_point read) { return Clock::now() - read > std::chrono::seconds(kListSeconds); }

// With g_mutex held: the next page of a list.
void ask_page(const std::string& key, Ask a) {
  List& l = g_lists[key];
  if (l.asking) return;
  l.asking = true;
  if (l.known.cards.empty()) l.known.state = State::Waiting;
  a.cursor = l.next;
  a.limit = kPageMost;
  post([key, a] {
    const Reply r = get(cards_url(a), kAnswerMost);
    Page page;
    std::string error;
    const bool ok = r.status == 200 && read_cards(r.body, page, &error);
    if (r.status == 400) read_cards(r.body, page, &error);   // a refusal: the site says why
    std::lock_guard<std::mutex> lock(g_mutex);
    List& l = g_lists[key];
    l.asking = false;
    if (!ok) { l.known.error = r.status == 200 || r.status == 400 ? (error.empty() ? "The site's answer could not be read." : error) : trouble(r); if (l.known.cards.empty()) l.known.state = State::Failed; l.known.more = false; return; }
    if (a.cursor.empty()) { l.known.cards.clear(); l.read = Clock::now(); }
    for (Card& c : page.cards) l.known.cards.push_back(std::move(c));
    l.known.total = page.total;
    l.next = page.next;
    l.known.more = !page.next.empty() && !page.cards.empty();
    l.known.state = State::Ready;
    l.known.error.clear();
  });
}

}  // namespace

void start(Transport transport, const std::string& user_agent, DiscFile disc) {
  stop();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_transport = std::move(transport);
  g_agent = user_agent;
  g_disc = std::move(disc);
  g_running = true;
  g_worker = std::thread(work);
  static bool at_exit = false;        // the program ending with the worker still there: stopped first
  if (!at_exit) { at_exit = true; std::atexit([] { stop(); }); }
}

void stop() {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_running && !g_worker.joinable()) return;
    g_running = false;
    g_jobs.clear();
    g_wake.notify_all();
  }
  if (g_worker.joinable()) g_worker.join();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_lists.clear(); g_counts.clear(); g_pictures.clear(); g_downloads.clear();
  g_busy = false;
}

void wait_idle() {
  std::unique_lock<std::mutex> lock(g_mutex);
  g_idle.wait(lock, [] { return !g_running || (g_jobs.empty() && !g_busy); });
}

Cards cards(const Ask& ask, size_t want) {
  const std::string key = key_of(ask);
  std::lock_guard<std::mutex> lock(g_mutex);
  List& l = g_lists[key];
  if (!l.asking) {
    if (l.known.state == State::None) ask_page(key, ask);
    else if (l.known.state == State::Ready && l.known.more && l.known.cards.size() < want) ask_page(key, ask);
    else if (l.known.state == State::Ready && stale(l.read) && want <= (size_t)kPageMost) { l.next.clear(); ask_page(key, ask); }   // at its top again after ten minutes: read anew
  }
  return l.known;
}

void again(const Ask& ask) {
  const std::string key = key_of(ask);
  std::lock_guard<std::mutex> lock(g_mutex);
  List& l = g_lists[key];
  if (l.asking) return;
  if (l.known.cards.empty()) l.next.clear();
  l.known.more = true;
  ask_page(key, ask);
}

Counts counts(Kind kind) {
  std::lock_guard<std::mutex> lock(g_mutex);
  CountsOf& c = g_counts[(int)kind];
  if (!c.asking && (c.known.state == State::None || (c.known.state == State::Ready && stale(c.read)) || (c.known.state == State::Failed && Clock::now() - c.read > std::chrono::seconds(20)))) {
    c.asking = true;
    if (c.known.state != State::Ready) c.known.state = State::Waiting;
    post([kind] {
      const Reply r = get(counts_url(kind), kAnswerMost);
      std::map<int, int> by;
      int total = 0;
      const bool ok = r.status == 200 && read_counts(r.body, by, &total);
      std::lock_guard<std::mutex> lock(g_mutex);
      CountsOf& c = g_counts[(int)kind];
      c.asking = false;
      c.read = Clock::now();
      if (ok) { c.known.by_subject = std::move(by); c.known.total = total; c.known.state = State::Ready; }
      else if (c.known.state != State::Ready) c.known.state = State::Failed;
    });
  }
  return c.known;
}

std::shared_ptr<const std::vector<uint8_t>> picture(const std::string& url) {
  if (!own_address(url)) return nullptr;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_pictures.size() > kPicturesMost && !g_pictures.count(url)) {   // a long browse: the oldest half goes
    size_t n = 0;
    for (auto it = g_pictures.begin(); it != g_pictures.end();) it = (n++ % 2 == 0 && !it->second.asking) ? g_pictures.erase(it) : std::next(it);
  }
  Picture& p = g_pictures[url];
  if (p.bytes || p.asking || p.failed) return p.bytes;
  p.asking = true;
  post([url] {
    const Reply r = get(url, kPictureMost);
    std::lock_guard<std::mutex> lock(g_mutex);
    Picture& p = g_pictures[url];
    p.asking = false;
    if (r.status == 200 && !r.body.empty()) p.bytes = std::make_shared<const std::vector<uint8_t>>(r.body.begin(), r.body.end());
    else p.failed = true;
  });
  return nullptr;
}

void download(const Card& card) {
  if (!card.ready()) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  Download& d = g_downloads[card.sha256];
  if (d.state == State::Waiting) return;
  d = Download();
  d.state = State::Waiting;
  post([card] {
    Download out;
    DiscFile disc;
    { std::lock_guard<std::mutex> lock(g_mutex); disc = g_disc; }
    downloads::Took took = downloads::have(card.sha256) ? downloads::Took::Had : downloads::Took::NotACard;
    if (took != downloads::Took::Had) {
      const Reply r = get(card.download, (size_t)kFileMost + 1);
      if (r.status != 200) { out.state = State::Failed; out.error = r.status == 404 ? "It is no longer on SSBM Nucleus." : trouble(r); }
      else took = downloads::put(card, std::vector<uint8_t>(r.body.begin(), r.body.end()));
    }
    if (out.state != State::Failed) {
      switch (took) {
        case downloads::Took::Kept: case downloads::Took::Had: out.result = install(card, disc); out.state = State::Ready; break;
        case downloads::Took::WrongSize: case downloads::Took::WrongHash: out.state = State::Failed; out.error = "What arrived is not the file the site lists. It was not kept."; break;
        case downloads::Took::NotWritten: out.state = State::Failed; out.error = "The file could not be written to this PC."; break;
        default: out.state = State::Failed; out.error = "The site has not finished reading this file yet."; break;
      }
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_downloads[card.sha256] = std::move(out);
  }, true);
}

Download download_of(const std::string& sha256) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_downloads.find(sha256);
  return it == g_downloads.end() ? Download() : it->second;
}

void want(const Skin& skin) {
  const Skin::Source src = skin.source;
  if (src.sha256.size() != 64 || src.id <= 0 || src.mod <= 0 || downloads::have(src.sha256)) return;
  static std::map<std::string, bool> asked;   // g_mutex
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_running || asked[src.sha256]) return;
  asked[src.sha256] = true;
  Card card;                                   // what is known of it: enough to keep it under its hash
  card.id = src.id; card.mod = src.mod; card.sha256 = src.sha256;
  card.kind = skin.stage ? Kind::StageSkin : Kind::Costume;
  card.subject = skin.stage ? -1 : skin.subject;
  card.costume = skin.stage ? -1 : skin.costume;
  if (skin.stage) if (const char* f = stage_file_of(skin.subject)) card.stage_file = f;
  card.title = skin.name;
  card.download = view_url(std::string(kBase) + "/mods/" + std::to_string(src.mod) + "/download?file=" + std::to_string(src.id));
  post([card]() mutable {
    const Reply r = get(card.download, (size_t)kFileMost + 1);
    if (r.status != 200 || r.body.empty() || r.body.size() > (size_t)kFileMost) return;
    card.size = (int64_t)r.body.size();        // the hash decides; the size is whatever that file's is
    downloads::put(card, std::vector<uint8_t>(r.body.begin(), r.body.end()));
  });
}

void forget(const std::string& sha256) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_downloads.find(sha256);
  if (it != g_downloads.end() && it->second.state != State::Waiting) g_downloads.erase(it);
}

}  // namespace cosmetics::nucleus::net
