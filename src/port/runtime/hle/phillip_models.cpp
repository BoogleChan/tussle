// Phillip's published models: the index, downloads and each model's own metadata (phillip_models.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "phillip_models.h"

#include "host.h"

#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

namespace phillip_models {
namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

constexpr const char* kIndexUrl = "https://huggingface.co/vladfi/phillip-models/resolve/main/index-v1.json";
// Models come only from Phillip's own repository (its per-file URLs in the index).
constexpr const char* kModelPrefix = "https://huggingface.co/vladfi/phillip-models/";

// Melee Unlocked's models of pros (its Fight a pro, ProAI/catalog.json of 1.1.7), each a file of its content-1 release.
// Mang0's for any opponent is only inside the game's own zip, so it comes with ours (tools/fetch_pro_ai.py).
constexpr const char* kProPrefix = "https://github.com/hero88go/melee-unlocked/releases/download/content-1/";
constexpr const char* kWithTheGame = "falco_d18_mang0_v1";
struct ProModel { const char* name; const char* pro; int character, opponent, delay; uint64_t size; const char* sha256; };
constexpr ProModel kProModels[] = {
    {"falco_d18_mang0_v1", "mang0", 22, -1, 18, 21292541, "a23192aa8aad28bca87ae01b1ee8555b90375962c53d7d1986d580c842a3de1d"},
    {"falco_d18_mang0_vsfalco_b70", "mang0", 22, 22, 18, 21292573, "3b86d28ec79ad2f0b8b87bffb6213e4a6a0be96e30f7166820f027cc83affdf5"},
    {"falco_d18_mang0_vsfalcon_more50", "mang0", 22, 2, 18, 21168494, "33fb8daa5b60d51338621a054410cb841bc6b9ba93fa22164d8289c9c0e1af4a"},
    {"falco_d18_mang0_vsfox_b70", "mang0", 22, 1, 18, 21292576, "0cc43e092a837ab8cc25c1824fcce1406be0198ec8cd344c650f29c5500abd87"},
    {"falco_d18_mang0_vsmarth_b70", "mang0", 22, 18, 18, 21292558, "3c5c3f1e14d1b4fba852574c3d03ebf4c10444fa44b1cc4d6d9da2f6df5bf2f7"},
    {"falco_d18_mang0_vssheik_b70", "mang0", 22, 7, 18, 21168454, "057dd0fbbe7484c6dd8eb76b80ec47a50b85abeee19013fc52ab14c236ed075a"},
    {"marth_d18_zain_vsfalco_more50", "zain", 18, 22, 18, 21291520, "51b3537315e733fa16ca166a9344e28535715c37105663dd0828f2fec6be510b"},
    {"marth_d18_zain_vsfox_b70", "zain", 18, 1, 18, 21291481, "a73b478586d8f0891126acef7e2622fae20b46064e4a7cc67044ae136ebb94a5"},
    {"fox_d18_cody_vsfox_rl3b70", "cody", 1, 1, 18, 21291546, "090bd74f9eaa27811e5e197bdb16c6281abcf920780731d9cf048ccf7031cd16"},
    {"fox_d18_cody_vsmarth_rl3b50", "cody", 1, 18, 18, 21167248, "7af706950a64bff52a28b4635d0e17b5156c6f8b265fcec1cd304e307993b678"},
    {"yoshi_d18_amsa_vsmarth_mtb50", "amsa", 14, 18, 18, 21167484, "d5b8ce138a8464c6947ed4873b10bde2c525829bcc1adbfa757d965bc1366cf0"},
    {"cptfalcon_d21_wizzrobe_v1_b50", "wizzrobe", 2, -1, 21, 82833094, "d51a102cf8783c4cf23641545e7aed6c2fbe82a09e0220ea8efaa04763faf580"},
    {"cptfalcon_d21_wizzrobe_vsfox_b30", "wizzrobe", 2, 1, 21, 82833039, "77d638ff936a69c3d438e1f82e206aabc544c4c207c46262cd8800451ad9fc3a"},
    {"luigi_d18_rapmonster_v1_b50", "rapmonster", 17, -1, 18, 21167254, "6b139b30997d444f9187f2375d3fb00f63ed0c4853b5031037c6391b27706e4e"},
    {"luigi_d18_rapmonster_vsfox_b70", "rapmonster", 17, 1, 18, 21167253, "6f10297b574931588733d0920223848895165c0dbd9dd7e4295e9baa1f97db2c"},
    {"sheik_d18_jmook_v1_b50", "jmook", 7, -1, 18, 21167440, "b4aad693fb6e67b269fb516ad48167615cba1f21050338106cbdc5761036973a"},
    {"sheik_d18_jmook_vsfalco_b50", "jmook", 7, 22, 18, 21167439, "a8bd139c264efea331d12709e469da744e7a1b96d1b6121e489f150c0a403c30"},
    {"sheik_d18_jmook_vsfox_b30", "jmook", 7, 1, 18, 21167435, "1b39b3239cc10cd754356147158ae20ed8b3f75143e59085be49598f0e06639d"},
    {"sheik_d18_jmook_vsmarth_b70", "jmook", 7, 18, 18, 21167441, "3924a8eba0c8644ef6ccf684f9e0a8ea956863e7c371977bfd5cfa8ec742babb"},
};

// libmelee's character names, as the index writes them, and the game's internal ids (libmelee's
// Character enum is the internal numbering).
struct CharName { const char* libmelee; int id; const char* shown; const char* brief; };
constexpr CharName kChars[] = {
    {"MARIO", 0, "Mario", "Mario"}, {"FOX", 1, "Fox", "Fox"}, {"CPTFALCON", 2, "Captain Falcon", "Falcon"},
    {"DK", 3, "Donkey Kong", "DK"}, {"KIRBY", 4, "Kirby", "Kirby"}, {"BOWSER", 5, "Bowser", "Bowser"},
    {"LINK", 6, "Link", "Link"}, {"SHEIK", 7, "Sheik", "Sheik"}, {"NESS", 8, "Ness", "Ness"}, {"PEACH", 9, "Peach", "Peach"},
    {"POPO", 10, "Ice Climbers", "ICs"}, {"NANA", 11, "Nana", "Nana"}, {"PIKACHU", 12, "Pikachu", "Pikachu"},
    {"SAMUS", 13, "Samus", "Samus"}, {"YOSHI", 14, "Yoshi", "Yoshi"}, {"JIGGLYPUFF", 15, "Jigglypuff", "Puff"},
    {"MEWTWO", 16, "Mewtwo", "Mewtwo"}, {"LUIGI", 17, "Luigi", "Luigi"}, {"MARTH", 18, "Marth", "Marth"},
    {"ZELDA", 19, "Zelda", "Zelda"}, {"YLINK", 20, "Young Link", "YLink"}, {"DOC", 21, "Dr. Mario", "Doc"},
    {"FALCO", 22, "Falco", "Falco"}, {"PICHU", 23, "Pichu", "Pichu"}, {"GAMEANDWATCH", 24, "Mr. Game & Watch", "G&W"},
    {"GANONDORF", 25, "Ganondorf", "Ganon"}, {"ROY", 26, "Roy", "Roy"}};
const char* brief_name(int id) {
  for (const CharName& c : kChars) if (c.id == id) return c.brief;
  return "?";
}

int char_id(const json& v) {
  if (v.is_number_integer()) return v.get<int>();
  if (!v.is_string()) return -1;
  std::string s = v.get<std::string>();
  for (char& c : s) c = (char)std::toupper((unsigned char)c);
  for (const CharName& c : kChars) if (s == c.libmelee) return c.id;
  return -1;
}

bool safe_name(const std::string& n) {
  if (n.empty() || n.size() > 120 || n.find("..") != std::string::npos) return false;
  for (char c : n) if (!std::isalnum((unsigned char)c) && c != '_' && c != '-' && c != '.') return false;
  return true;
}

std::string exe_dir() {
#ifdef _WIN32
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::string dir = fs::path(exe).parent_path().u8string();
#else
  char exe[PATH_MAX] = {};
  const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  std::string dir = n > 0 ? fs::path(std::string(exe, (size_t)n)).parent_path().u8string() : std::string(".");
#endif
  return dir + "/";
}

// ---- state -----------------------------------------------------------------------------------
struct State {
  std::mutex m;
  bool loaded = false;
  std::vector<Model> list;
  std::atomic<uint64_t> gen{1};
  int refresh = 0;
  std::string refresh_error;
  bool refreshing = false;
  std::deque<std::string> queue;
  std::string current;          // downloading now
  bool worker = false;
  std::atomic<bool> cancel_current{false};
  std::map<std::string, Info> info;
};
State& st() { static State* s = new State; return *s; }   // never destroyed: threads may outlive main

void bump() { st().gen.fetch_add(1); }

Model* find(const std::string& name) {
  for (Model& m : st().list) if (m.name == name) return &m;
  return nullptr;
}

bool file_exists(const std::string& p) {
  std::error_code ec;
  return fs::is_regular_file(fs::u8path(p), ec);
}

bool parse_index(const std::string& text, std::vector<Model>& out, std::string& why) {
  const json doc = json::parse(text, nullptr, false);
  const json* arr = nullptr;
  if (doc.is_object() && doc.count("models") && doc["models"].is_array()) arr = &doc["models"];
  else if (doc.is_array()) arr = &doc;
  if (!arr) { why = "not Phillip's model index"; return false; }
  for (const json& e : *arr) {
    if (!e.is_object()) continue;
    Model m;
    m.name = e.value("name", std::string());
    m.agent_type = e.value("agent_type", std::string());
    m.sha256 = e.value("sha256", std::string());
    m.url = e.value("url", std::string());
    m.delay = e.value("delay", 0);
    if (e.count("size") && e["size"].is_number()) m.size = e["size"].get<uint64_t>();
    if (e.count("characters") && e["characters"].is_array())
      for (const json& c : e["characters"]) if (int id = char_id(c); id >= 0) m.characters.push_back(id);
    if (e.count("opponents") && e["opponents"].is_array())
      for (const json& c : e["opponents"]) if (int id = char_id(c); id >= 0) m.opponents.push_back(id);
    for (char& c : m.sha256) c = (char)std::tolower((unsigned char)c);
    for (char& c : m.agent_type) c = (char)std::tolower((unsigned char)c);   // the index writes "RL", "IMITATION"
    if (!safe_name(m.name) || m.sha256.size() != 64 || m.url.rfind(kModelPrefix, 0) != 0 || m.characters.empty()) continue;
    out.push_back(std::move(m));
  }
  if (out.empty()) { why = "the index lists no model this game can use"; return false; }
  std::sort(out.begin(), out.end(), [](const Model& a, const Model& b) {
    const std::string la = label(a), lb = label(b);
    return la != lb ? la < lb : a.name < b.name;
  });
  return true;
}

void add_pros(std::vector<Model>& list) {
  for (const ProModel& p : kProModels) {
    Model m;
    m.name = p.name;
    m.pro = p.pro;
    m.characters = {p.character};
    if (p.opponent >= 0) m.opponents = {p.opponent};
    m.delay = p.delay;
    m.agent_type = p.opponent >= 0 ? "rl" : "imitation";
    m.size = p.size;
    m.sha256 = p.sha256;
    if (m.name != kWithTheGame) m.url = kProPrefix + m.name + ".onnx";
    list.push_back(std::move(m));
  }
}

void mark_present(std::vector<Model>& list) {
  for (Model& m : list) m.present = file_exists(path_of(m.name));
}

void load_locked() {
  State& s = st();
  if (s.loaded) return;
  s.loaded = true;
  std::vector<Model> list;
  if (std::ifstream f(fs::u8path(folder() + "index-v1.json"), std::ios::binary); f) {
    std::stringstream ss;
    ss << f.rdbuf();
    std::string why;
    if (!parse_index(ss.str(), list, why)) { host::log("phillip: the saved index is unusable (%s)", why.c_str()); list.clear(); }
    else host::log("phillip: index has %zu models", list.size());
  }
  add_pros(list);
  mark_present(list);
  s.list = std::move(list);
}

// ---- HTTP (WinHTTP; follows Hugging Face's redirect to its file storage) -------------------------
// sink gets each piece; false stops. total: the Content-Length (0 unknown).
bool http_get(const std::string& url, const std::function<bool(const uint8_t*, size_t, uint64_t total)>& sink, std::string& why) {
#ifdef _WIN32
  const std::wstring wurl = fs::u8path(url).wstring();
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof uc;
  wchar_t host[256] = {}, path[2048] = {};
  uc.lpszHostName = host; uc.dwHostNameLength = 255;
  uc.lpszUrlPath = path; uc.dwUrlPathLength = 2047;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) { why = "bad address"; return false; }
  HINTERNET session = WinHttpOpen(L"slippi-crt-recomp/phillip", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) session = WinHttpOpen(L"slippi-crt-recomp/phillip", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) { why = "no network"; return false; }
  WinHttpSetTimeouts(session, 10000, 10000, 30000, 30000);
  DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
  DWORD both = protocols | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
  if (!WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &both, sizeof both))
#endif
    WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
  bool good = false, stopped = false;
  HINTERNET conn = WinHttpConnect(session, host, uc.nPort, 0);
  if (conn) {
    HINTERNET req = WinHttpOpenRequest(conn, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (req) {
      if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr)) {
        DWORD code = 0, size = sizeof code;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
        wchar_t len_text[32] = {};
        DWORD len_size = sizeof len_text;
        uint64_t total = 0;
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, len_text, &len_size, WINHTTP_NO_HEADER_INDEX))
          total = std::wcstoull(len_text, nullptr, 10);
        if (code != 200) {
          why = "the server answered " + std::to_string(code);
        } else {
          std::vector<uint8_t> chunk(1 << 16);
          good = true;
          for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(req, chunk.data(), (DWORD)chunk.size(), &got)) { good = false; why = "the connection dropped"; break; }
            if (!got) break;
            if (!sink(chunk.data(), got, total)) { good = false; stopped = true; break; }
          }
        }
      } else {
        why = "could not reach " + fs::path(host).u8string();
      }
      WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(conn);
  } else {
    why = "could not reach " + fs::path(host).u8string();
  }
  WinHttpCloseHandle(session);
  if (stopped && why.empty()) why = "stopped";
  return good;
#else
  (void)url; (void)sink;
  why = "downloads need Windows";
  return false;
#endif
}

// ---- SHA-256 (BCrypt) ------------------------------------------------------------------------
class Sha256 {
public:
  Sha256() {
#ifdef _WIN32
    if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) BCryptCreateHash(alg_, &hash_, nullptr, 0, nullptr, 0, 0);
#endif
  }
  ~Sha256() {
#ifdef _WIN32
    if (hash_) BCryptDestroyHash(hash_);
    if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
#endif
  }
  void add(const uint8_t* p, size_t n) {
#ifdef _WIN32
    if (hash_) BCryptHashData(hash_, (PUCHAR)p, (ULONG)n, 0);
#else
    (void)p; (void)n;
#endif
  }
  std::string hex() {
    uint8_t out[32] = {};
#ifdef _WIN32
    if (!hash_ || BCryptFinishHash(hash_, out, 32, 0) != 0) return {};
#else
    return {};
#endif
    static const char* d = "0123456789abcdef";
    std::string s;
    for (uint8_t b : out) { s += d[b >> 4]; s += d[b & 15]; }
    return s;
  }
private:
#ifdef _WIN32
  BCRYPT_ALG_HANDLE alg_ = nullptr;
  BCRYPT_HASH_HANDLE hash_ = nullptr;
#endif
};

std::string today() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char b[16];
  std::strftime(b, sizeof b, "%Y-%m-%d", &tm);
  return b;
}

bool replace_file(const std::string& from, const std::string& to) {
#ifdef _WIN32
  return MoveFileExW(fs::u8path(from).wstring().c_str(), fs::u8path(to).wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
  std::error_code ec;
  fs::rename(fs::u8path(from), fs::u8path(to), ec);
  return !ec;
#endif
}

// ---- the download worker -----------------------------------------------------------------------
void download_one(const Model& m) {
  State& s = st();
  const std::string dest = path_of(m.name), part = dest + ".part";
  std::error_code ec;
  fs::create_directories(fs::u8path(folder()), ec);
  FILE* f = nullptr;
#ifdef _WIN32
  _wfopen_s(&f, fs::u8path(part).wstring().c_str(), L"wb");
#else
  f = std::fopen(part.c_str(), "wb");
#endif
  std::string why;
  bool good = f != nullptr;
  if (!f) why = "cannot write in " + folder();
  Sha256 sha;
  uint64_t done = 0;
  const double t0 = host::now_seconds();
  double last_report = 0;
  if (good) {
    good = http_get(m.url, [&](const uint8_t* p, size_t n, uint64_t total) {
      if (s.cancel_current.load()) return false;
      if (std::fwrite(p, 1, n, f) != n) { why = "the disk is full"; return false; }
      sha.add(p, n);
      done += n;
      const uint64_t whole = total ? total : m.size;
      const double now = host::now_seconds();
      if (whole && now - last_report > 0.1) {
        last_report = now;
        std::lock_guard<std::mutex> lk(s.m);
        if (Model* e = find(m.name)) e->progress = std::min(1.0, (double)done / (double)whole);
        bump();
      }
      return true;
    }, why);
    std::fclose(f);
  }
  if (good) {
    const std::string got = sha.hex();
    if (got != m.sha256) { good = false; why = "the file does not match its published SHA-256"; }
  }
  if (good && !replace_file(part, dest)) { good = false; why = "cannot write " + dest; }
  if (!good) fs::remove(fs::u8path(part), ec);
  if (s.cancel_current.load()) why = "cancelled";
  host::log("phillip: %s %s (%.1f MB in %.1f s)%s%s", m.name.c_str(), good ? "downloaded" : "not downloaded", (double)done / 1e6,
            host::now_seconds() - t0, good ? "" : ": ", good ? "" : why.c_str());
  std::lock_guard<std::mutex> lk(s.m);
  if (Model* e = find(m.name)) {
    e->present = good;
    e->download = good ? 0 : (why == "cancelled" ? 0 : -1);
    e->progress = 0;
    e->error = good ? std::string() : why;
  }
  s.info.erase(m.name);
  bump();
}

void worker() {
  State& s = st();
  for (;;) {
    Model m;
    {
      std::lock_guard<std::mutex> lk(s.m);
      if (s.queue.empty()) { s.worker = false; s.current.clear(); bump(); return; }
      s.current = s.queue.front();
      s.queue.pop_front();
      s.cancel_current = false;
      Model* e = find(s.current);
      if (!e || e->present) continue;
      e->download = 2;
      e->progress = 0;
      m = *e;
      bump();
    }
    download_one(m);
  }
}

// ---- the ONNX file's metadata, without onnxruntime ------------------------------------------------
// ModelProto (onnx.proto): metadata_props is field 14, a repeated StringStringEntryProto (key 1,
// value 2). Everything else, the graph and its weights included, is skipped by its length.
bool read_varint(std::istream& in, uint64_t& v) {
  v = 0;
  for (int shift = 0; shift < 64; shift += 7) {
    const int c = in.get();
    if (c == EOF) return false;
    v |= (uint64_t)(c & 0x7F) << shift;
    if (!(c & 0x80)) return true;
  }
  return false;
}
bool varint_at(const std::string& b, size_t& at, uint64_t& v) {
  v = 0;
  for (int shift = 0; shift < 64 && at < b.size(); shift += 7) {
    const uint8_t c = (uint8_t)b[at++];
    v |= (uint64_t)(c & 0x7F) << shift;
    if (!(c & 0x80)) return true;
  }
  return false;
}

std::string onnx_metadata(const std::string& path, const std::string& key) {
  std::ifstream in(fs::u8path(path), std::ios::binary);
  if (!in) return {};
  in.seekg(0, std::ios::end);
  const uint64_t end = (uint64_t)in.tellg();
  in.seekg(0);
  for (int fields = 0; fields < 100000 && (uint64_t)in.tellg() < end; ++fields) {
    uint64_t tag = 0, v = 0;
    if (!read_varint(in, tag)) return {};
    const int field = (int)(tag >> 3), wire = (int)(tag & 7);
    switch (wire) {
      case 0: if (!read_varint(in, v)) return {}; break;
      case 1: in.seekg(8, std::ios::cur); break;
      case 5: in.seekg(4, std::ios::cur); break;
      case 2: {
        if (!read_varint(in, v) || v > end) return {};
        if (field != 14 || v > (64u << 20)) { in.seekg((std::streamoff)v, std::ios::cur); break; }
        std::string entry((size_t)v, '\0');
        if (!in.read(entry.data(), (std::streamsize)v)) return {};
        std::string k, val;
        for (size_t at = 0; at < entry.size();) {
          uint64_t t = 0, n = 0;
          if (!varint_at(entry, at, t) || (t & 7) != 2 || !varint_at(entry, at, n) || at + n > entry.size()) break;
          ((t >> 3) == 1 ? k : val) = entry.substr(at, (size_t)n);
          at += (size_t)n;
        }
        if (k == key) return val;
        break;
      }
      default: return {};
    }
    if (!in) return {};
  }
  return {};
}

int version_of(const std::string& name, int part) {
  // "..._v6.2" -> 6, 2.
  const size_t v = name.rfind("_v");
  if (v == std::string::npos) return 0;
  int n = 0, k = 0;
  const char* p = name.c_str() + v + 2;
  while (*p) {
    if (std::isdigit((unsigned char)*p)) n = n * 10 + (*p - '0');
    else if (*p == '.') { if (k == part) return n; ++k; n = 0; }
    else return 0;
    ++p;
  }
  return k == part ? n : 0;
}

// ---- which model plays (the list held) -----------------------------------------------------------
bool plays(const Model& m, int self) { return std::find(m.characters.begin(), m.characters.end(), self) != m.characters.end(); }
bool imitation(const Model& m) { return m.agent_type == "imitation"; }

// Auto. One reaction time a fighter: the bot's 18 frames, or 21 for one with no 18-frame model of its own that played
// itself (Captain Falcon, Jigglypuff). here: of the downloaded ones, and then one of another reaction time will do.
Model* pick_auto(int self, int opponent, bool here) {
  const auto own = [&](const Model& m) { return m.pro.empty() && m.characters.size() == 1 && m.characters[0] == self; };
  bool fast = false, slow = false;
  for (const Model& m : st().list)
    if (own(m) && !imitation(m)) { fast = fast || m.delay == 18; slow = slow || m.delay == 21; }
  const int delay = !fast && slow ? 21 : 18;
  Model* best = nullptr;
  long best_score = -1;
  for (Model& m : st().list) {
    if (!own(m) || (here && !m.present)) continue;
    const bool against = opponent >= 0 && std::find(m.opponents.begin(), m.opponents.end(), opponent) != m.opponents.end();
    long rank;
    if (imitation(m)) rank = 1;
    else if (m.delay != delay) { if (!here) continue; rank = 0; }
    else if (against && m.opponents.size() == 1) rank = 5;
    else if (against || (m.opponents.empty() && opponent >= 0)) rank = 4;
    else if (m.opponents.size() == 1 && m.opponents[0] == self) rank = 3;
    else rank = 2;
    const long score = rank * 10000000L + (rank == 0 && against ? 5000000L : 0L) + version_of(m.name, 0) * 1000L + version_of(m.name, 1);
    if (score > best_score) { best_score = score; best = &m; }
  }
  return best;
}

Model* pick_basic(int self) {
  Model* best = nullptr;
  for (Model& m : st().list)
    if (m.pro.empty() && imitation(m) && m.characters.size() == 1 && m.characters[0] == self &&
        (!best || version_of(m.name, 0) > version_of(best->name, 0)))
      best = &m;
  return best;
}

// A pro: their model for the matchup; Phillip's for it, told to play like them, when they have none for any opponent;
// that one; else Phillip's basic one for the fighter (Melee Unlocked's order).
Model* pick_pro(const Preset& pro, int self, int opponent, bool here) {
  if (pro.fighter != self) return nullptr;
  Model *match = nullptr, *any = nullptr;
  for (Model& m : st().list) {
    if (m.pro != pro.id + 1 || (here && !m.present)) continue;
    if (m.opponents.empty()) { if (m.present || !m.url.empty()) any = &m; }
    else if (m.opponents[0] == opponent) match = &m;
  }
  if (match || any) return match ? match : any;
  if (here || std::string(pro.id) == "@mang0") return pick_auto(self, opponent, here);   // (his file for anyone was deleted)
  Model* m = pick_auto(self, opponent, false);
  if (m && !imitation(*m) && m->opponents.size() == 1 && m->opponents[0] == opponent) return m;
  return pick_basic(self);
}

Model* pick(int self, int opponent, const std::string& choice, bool here) {
  const Preset* p = preset(choice);
  if (!p) {
    Model* m = find(choice);
    if (m && plays(*m, self) && (!here || m->present)) return m;
    return pick_auto(self, opponent, here);
  }
  switch (p->kind) {
    case Preset::Level: {
      Model* m = find(p->id + 1);
      return m && plays(*m, self) && (!here || m->present) ? m : nullptr;   // never another: it plays as strong as it says
    }
    case Preset::Basic: {
      Model* m = pick_basic(self);
      return !m || !here || m->present ? m : pick_auto(self, opponent, true);
    }
    case Preset::Pro: return pick_pro(*p, self, opponent, here);
    default: return pick_auto(self, opponent, here);
  }
}

}  // namespace

const std::vector<Preset>& presets() {
  static const std::vector<Preset> all = {
      {Preset::Auto, "*", "Auto"},
      {Preset::Level, "@super-gm", "Super GM"}, {Preset::Level, "@gm", "GM"}, {Preset::Level, "@master", "Master"},
      {Preset::Level, "@diamond", "Diamond"}, {Preset::Level, "@plat", "Plat"}, {Preset::Level, "@gold", "Gold"},
      {Preset::Level, "@silver", "Silver"}, {Preset::Level, "@bronze", "Bronze"},
      {Preset::Basic, "@basic", "Basic"},
      {Preset::Pro, "@mang0", "Mang0", 22, 0, "Mang0"}, {Preset::Pro, "@zain", "Zain", 18, 1, "Zain"},
      {Preset::Pro, "@cody", "Cody", 1, 3, "Cody"}, {Preset::Pro, "@amsa", "aMSa", 14, 1, "Amsa"},
      {Preset::Pro, "@wizzrobe", "Wizzrobe", 2, 0, ""}, {Preset::Pro, "@rapmonster", "RapMonster", 17, 2, "RAPM#151"},
      {Preset::Pro, "@jmook", "Jmook", 7, 0, "JM#0"}};
  return all;
}

const Preset* preset(const std::string& choice) {
  if (choice.empty()) return &presets()[0];
  for (const Preset& p : presets()) if (choice == p.id) return &p;
  return nullptr;
}

std::string folder() {
  if (const char* v = std::getenv("MELEE_PHILLIP_DIR")) {
    std::string d = v;
    if (!d.empty() && d.back() != '/' && d.back() != '\\') d += '/';
    return d;
  }
  return exe_dir() + "Phillip/";
}

std::string path_of(const std::string& name) { return folder() + name + ".onnx"; }

std::vector<Model> models() {
  std::lock_guard<std::mutex> lk(st().m);
  load_locked();
  return st().list;
}

uint64_t generation() { return st().gen.load(); }

void refresh() {
  State& s = st();
  {
    std::lock_guard<std::mutex> lk(s.m);
    load_locked();
    if (s.refreshing) return;
    s.refreshing = true;
    s.refresh = 1;
    bump();
  }
  std::thread([] {
    State& s = st();
    std::string text, why;
    const bool got = http_get(kIndexUrl, [&](const uint8_t* p, size_t n, uint64_t) {
      if (text.size() + n > (16u << 20)) return false;
      text.append((const char*)p, n);
      return true;
    }, why);
    std::vector<Model> list;
    bool good = got && parse_index(text, list, why);
    if (good) {
      std::error_code ec;
      fs::create_directories(fs::u8path(folder()), ec);
      const std::string dest = folder() + "index-v1.json", tmp = dest + ".part";
      std::ofstream out(fs::u8path(tmp), std::ios::binary);
      out.write(text.data(), (std::streamsize)text.size());
      out.close();
      good = out.good() && replace_file(tmp, dest);
      if (!good) why = "cannot write in " + folder();
      std::ofstream(fs::u8path(folder() + "index-v1.date")) << today() << "\n";
    }
    host::log("phillip: index %s%s%s", good ? "refreshed: " : "not refreshed: ", good ? std::to_string(list.size()).c_str() : why.c_str(),
              good ? " models" : "");
    std::lock_guard<std::mutex> lk(s.m);
    if (good) {
      add_pros(list);
      mark_present(list);
      // A download in progress or waiting keeps its state.
      for (Model& m : list)
        if (const Model* old = find(m.name)) { m.download = old->download; m.progress = old->progress; m.error = old->error; }
      s.list = std::move(list);
    }
    s.refresh = good ? 0 : -1;
    s.refresh_error = good ? std::string() : why;
    s.refreshing = false;
    bump();
  }).detach();
}

int refresh_state() { std::lock_guard<std::mutex> lk(st().m); return st().refresh; }
std::string refresh_error() { std::lock_guard<std::mutex> lk(st().m); return st().refresh_error; }

std::string index_date() {
  std::ifstream f(fs::u8path(folder() + "index-v1.date"));
  std::string d;
  std::getline(f, d);
  if (d.empty() && file_exists(folder() + "index-v1.json")) return "earlier";
  return d;
}

void download(const std::string& name, bool first) {
  State& s = st();
  std::lock_guard<std::mutex> lk(s.m);
  load_locked();
  Model* m = find(name);
  if (!m || m->present || m->url.empty()) return;
  if (m->download == 1 && first) {   // waiting already
    s.queue.erase(std::remove(s.queue.begin(), s.queue.end(), name), s.queue.end());
    s.queue.push_front(name);
  }
  if (m->download > 0) return;
  m->download = 1;
  m->error.clear();
  if (first) s.queue.push_front(name);
  else s.queue.push_back(name);
  bump();
  if (!s.worker) { s.worker = true; std::thread(worker).detach(); }
}

void cancel(const std::string& name) {
  State& s = st();
  std::lock_guard<std::mutex> lk(s.m);
  for (auto it = s.queue.begin(); it != s.queue.end();) it = *it == name ? s.queue.erase(it) : it + 1;
  if (s.current == name) s.cancel_current = true;
  if (Model* m = find(name); m && m->download == 1) m->download = 0;
  bump();
}

bool remove(const std::string& name) {
  State& s = st();
  std::lock_guard<std::mutex> lk(s.m);
  Model* m = find(name);
  if (!m || !m->present || s.current == name) return false;
  std::error_code ec;
  fs::remove(fs::u8path(path_of(name)), ec);
  m->present = file_exists(path_of(name));
  s.info.erase(name);
  bump();
  return !m->present;
}

Info info(const std::string& name) {
  State& s = st();
  {
    std::lock_guard<std::mutex> lk(s.m);
    auto it = s.info.find(name);
    if (it != s.info.end()) return it->second;
  }
  Info out;
  if (safe_name(name) && file_exists(path_of(name))) {
    const json meta = json::parse(onnx_metadata(path_of(name), "slippi_ai"), nullptr, false);
    if (meta.is_object()) {
      out.ok = true;
      // One name per code: the shortest of its spellings without a tag ("Zain" before "ZAIN#0").
      std::map<int, std::string> by_code;
      if (meta.count("name_map") && meta["name_map"].is_object())
        for (auto it = meta["name_map"].begin(); it != meta["name_map"].end(); ++it) {
          if (!it.value().is_number_integer()) continue;
          const int code = it.value().get<int>();
          const std::string& n = it.key();
          auto have = by_code.find(code);
          auto better = [](const std::string& a, const std::string& b) {
            const bool ta = a.find('#') != std::string::npos, tb = b.find('#') != std::string::npos;
            return ta != tb ? !ta : a.size() != b.size() ? a.size() < b.size() : a < b;
          };
          if (have == by_code.end() || better(n, have->second)) by_code[code] = n;
        }
      // The player it was trained as (a reinforcement-learned model's agent_config.name) first.
      std::string trained;
      if (meta.count("agent_config") && meta["agent_config"].is_object() && meta["agent_config"].count("name")) {
        const json& n = meta["agent_config"]["name"];
        if (n.is_string()) trained = n.get<std::string>();
        else if (n.is_array() && !n.empty() && n[0].is_string()) trained = n[0].get<std::string>();
      }
      if (!trained.empty() && meta.count("name_map") && meta["name_map"].is_object() && meta["name_map"].count(trained) &&
          meta["name_map"][trained].is_number_integer())
        trained = by_code[meta["name_map"][trained].get<int>()];
      else trained.clear();
      if (!trained.empty()) out.names.push_back(trained);
      for (const auto& [code, n] : by_code) if (n != trained) out.names.push_back(n);
      out.default_name = out.names.empty() ? std::string() : out.names[0];
      try { out.delay = meta.at("config").at("policy").at("delay").get<int>(); } catch (const json::exception&) {}
    }
  }
  std::lock_guard<std::mutex> lk(s.m);
  s.info[name] = out;
  return out;
}

std::string wants(int self, int opponent, const std::string& choice) {
  std::lock_guard<std::mutex> lk(st().m);
  load_locked();
  const Model* m = pick(self, opponent, choice, false);
  return m ? m->name : std::string();
}

std::string choose(int self, int opponent, const std::string& choice, bool check_files) {
  std::lock_guard<std::mutex> lk(st().m);
  load_locked();
  while (Model* m = pick(self, opponent, choice, true)) {
    if (!check_files || file_exists(path_of(m->name))) return m->name;
    m->present = false;   // deleted by hand: the next best
    bump();
  }
  return {};
}

int character_of(const std::string& name) {
  if (!name.empty()) if (const Preset* p = preset(name)) return p->fighter;
  std::lock_guard<std::mutex> lk(st().m);
  load_locked();
  for (const Model& m : st().list)
    if ((name.empty() ? m.present && m.pro.empty() : m.name == name) && !m.characters.empty()) return m.characters[0];
  return -1;
}

std::string character_name(int id) {
  for (const CharName& c : kChars) if (c.id == id) return c.shown;
  return "?";
}

std::string label(const Model& m) {
  std::string s;
  for (size_t i = 0; i < m.characters.size(); ++i) s += std::string(i ? "/" : "") + brief_name(m.characters[i]);
  s += " vs ";
  if (m.opponents.empty()) s += "all";
  for (size_t i = 0; i < m.opponents.size() && i < 3; ++i) s += std::string(i ? "/" : "") + brief_name(m.opponents[i]);
  if (m.opponents.size() > 3) s += "/...";
  return s;
}

}  // namespace phillip_models
