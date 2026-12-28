// Cosmetics, module nucleus: see nucleus.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "nucleus.h"

#include <algorithm>
#include <cstring>

#include <nlohmann/json.hpp>

#include "skin.h"

namespace cosmetics::nucleus {
namespace {

using json = nlohmann::json;

// The site's fighters by skin.h's ids: its slug, then every other spelling its page lists (letters and digits only,
// lower case, "&" as "and": the way the site itself compares them).
struct Name { int subject; const char* slug; const char* also[8]; };
constexpr Name kNames[] = {
    {0, "captain-falcon", {"cfalcon", "captfalcon", "falcon"}},
    {1, "donkey-kong", {"dk"}},
    {2, "fox", {}},
    {3, "mr-game-and-watch", {"gameandwatch", "gandw", "gnw"}},
    {4, "kirby", {}},
    {5, "bowser", {"koopa"}},
    {6, "link", {}},
    {7, "luigi", {}},
    {8, "mario", {}},
    {9, "marth", {}},
    {10, "mewtwo", {"m2"}},
    {11, "ness", {}},
    {12, "peach", {}},
    {13, "pikachu", {"pika"}},
    {14, "ice-climbers", {"iceclimberspopo", "iceclimbersnana", "iceclimber", "ics", "popo", "nana"}},
    {15, "jigglypuff", {"puff", "jiggs", "jiggly", "purin"}},
    {16, "samus", {}},
    {17, "yoshi", {}},
    {18, "zelda", {}},
    {19, "sheik", {"shiek", "seak"}},
    {20, "falco", {}},
    {21, "young-link", {"younglinkgirl", "ylink"}},
    {22, "dr-mario", {"doctormario", "doc"}},
    {23, "roy", {}},
    {24, "pichu", {}},
    {25, "ganondorf", {"ganon"}},
};

// The versus stages' files by Slippi's stage id (the decomp's stage table; Pokemon Stadium's is the language's).
struct Stage { int id; const char* file; };
constexpr Stage kStages[] = {
    {2, "GrIz.dat"}, {3, "GrPs.usd"}, {4, "GrCs.dat"}, {5, "GrKg.dat"}, {6, "GrZe.dat"}, {7, "GrCn.dat"}, {8, "GrSt.dat"},
    {9, "GrOt.dat"}, {10, "GrMc.dat"}, {11, "GrRc.dat"}, {12, "GrGd.dat"}, {13, "GrGb.dat"}, {14, "GrSh.dat"},
    {15, "GrKr.dat"}, {16, "GrYt.dat"}, {17, "GrGr.dat"}, {18, "GrFs.dat"}, {19, "GrI1.dat"}, {20, "GrI2.dat"},
    {22, "GrVe.dat"}, {23, "GrPu.dat"}, {24, "GrBb.dat"}, {25, "GrIm.dat"}, {27, "GrFz.dat"}, {28, "GrOp.dat"},
    {29, "GrOy.dat"}, {30, "GrOk.dat"}, {31, "GrNBa.dat"}, {32, "GrNLa.dat"},
};

char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

// Letters and digits only, lower case, "&" as "and".
std::string plain(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '&') out += "and";
    else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) out += low(c);
  }
  return out;
}

// Another party's text, for our font and our lists: printable ASCII, no more than `most`.
std::string text(const json& o, const char* key, size_t most) {
  const auto it = o.find(key);
  std::string out;
  if (it == o.end() || !it->is_string()) return out;
  for (unsigned char c : it->get_ref<const std::string&>()) {
    if (out.size() >= most) break;
    if (c >= ' ' && c < 127) out += (char)c;
    else if (c == '\n' || c == '\t') out += ' ';
  }
  return out;
}
std::string address(const json& o, const char* key) {
  const auto it = o.find(key);
  if (it == o.end() || !it->is_string()) return {};
  const std::string& s = it->get_ref<const std::string&>();
  return own_address(s) ? s : std::string();
}
int64_t whole(const json& o, const char* key, int64_t least, int64_t most) {
  const auto it = o.find(key);
  if (it == o.end() || !it->is_number_integer()) return 0;
  const int64_t v = it->get<int64_t>();
  return v < least || v > most ? 0 : v;
}

std::string percent(const std::string& v) {
  static const char* const kHex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : v) {
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else { out += '%'; out += kHex[c >> 4]; out += kHex[c & 15]; }
  }
  return out;
}

bool failed(const json& j, std::string* error) {
  if (!j.is_object()) { if (error) *error = "not an answer of the site's"; return true; }
  const auto e = j.find("error");
  if (e == j.end()) return false;
  if (error) {
    *error = e->is_object() ? text(*e, "message", 160) : e->is_string() ? text(j, "error", 160) : std::string();
    if (error->empty()) *error = "the site refused the request";
  }
  return true;
}

}  // namespace

const char* type_name(Kind k) { return k == Kind::Costume ? "costume" : k == Kind::StageSkin ? "stage_skin" : "effects"; }

const char* slug(int subject) {
  if (subject == 26) subject = 14;   // Nana is Popo's
  for (const Name& n : kNames) if (n.subject == subject) return n.slug;
  return nullptr;
}

int subject_named(const std::string& character) {
  const std::string p = plain(character);
  if (p.empty()) return -1;
  for (const Name& n : kNames) {
    if (p == plain(n.slug)) return n.subject;
    for (const char* a : n.also) if (a && p == a) return n.subject;
  }
  return -1;
}

bool own_address(const std::string& url) {
  static const char* const kHosts[] = {"https://ssbmnucleus.net/", "https://media.ssbmnucleus.net/"};
  if (url.size() > 600) return false;
  for (unsigned char c : url) if (c <= ' ' || c >= 127 || c == '"' || c == '\\' || c == '<' || c == '>' || c == '@') return false;
  for (const char* h : kHosts) if (url.compare(0, std::strlen(h), h) == 0) return true;
  return false;
}

int stage_of(const std::string& stage_file) {
  const size_t dot = stage_file.rfind('.');
  const std::string stem = plain(stage_file.substr(0, dot));
  for (const Stage& s : kStages) if (stem == plain(std::string(s.file, std::strlen(s.file) - 4))) return s.id;
  return -1;
}
const char* stage_file_of(int stage) {
  for (const Stage& s : kStages) if (s.id == stage) return s.file;
  return nullptr;
}

std::string cards_url(const Ask& a) {
  std::string u = std::string(kBase) + "/cards?type=" + type_name(a.kind);
  if (a.kind != Kind::StageSkin) if (const char* s = slug(a.subject)) u += std::string("&character=") + s;
  if (a.mod > 0) u += "&mod_id=" + std::to_string(a.mod);
  std::string words = a.words.substr(0, 200);
  while (!words.empty() && words.back() == ' ') words.pop_back();
  if (!words.empty()) u += "&q=" + percent(words);
  if (a.newest) u += "&sort=newest";
  u += "&limit=" + std::to_string(std::clamp(a.limit, 1, kPageMost));
  if (!a.cursor.empty()) u += "&cursor=" + percent(a.cursor);
  return u;
}

std::string counts_url(Kind kind) { return std::string(kBase) + "/cards/counts?type=" + type_name(kind); }

std::string view_url(const std::string& download) {
  if (!own_address(download) || download.find("view=") != std::string::npos) return own_address(download) ? download : std::string();
  return download + (download.find('?') == std::string::npos ? "?view=1" : "&view=1");
}

std::string user_agent(const std::string& version, const std::string& contact) {
  std::string out = "slippi-crt-recomp";
  auto clean = [](const std::string& s, size_t most) {
    std::string o;
    for (unsigned char c : s) if (o.size() < most && c > ' ' && c < 127 && c != '(' && c != ')') o += (char)c;
    return o;
  };
  if (const std::string v = clean(version, 24); !v.empty()) out += "/" + v;
  if (const std::string c = clean(contact, 120); !c.empty()) out += " (+" + c + ")";
  return out;
}

bool read_cards(const std::string& body, Page& out, std::string* error) {
  out = Page();
  const json j = json::parse(body, nullptr, false);
  if (failed(j, error)) return false;
  const auto data = j.find("data");
  if (data == j.end() || !data->is_array()) { if (error) *error = "no list in the site's answer"; return false; }
  out.total = (int)whole(j, "total", 0, 10000000);
  out.next = text(j, "next_cursor", 200);
  for (const json& e : *data) {
    if (!e.is_object() || out.cards.size() >= (size_t)kPageMost) continue;
    Card c;
    c.id = whole(e, "id", 1, INT64_C(0x7FFFFFFF));
    c.mod = whole(e, "mod_id", 1, INT64_C(0x7FFFFFFF));
    const std::string type = text(e, "type", 16);
    if (!c.id || !c.mod || (type != "costume" && type != "stage_skin" && type != "effects")) continue;   // a kind Cosmetics doesn't take
    c.kind = type == "costume" ? Kind::Costume : type == "stage_skin" ? Kind::StageSkin : Kind::Effects;
    c.title = text(e, "title", 64);
    c.creator = text(e, "creator", 40);
    c.author = text(e, "author", 40);
    c.file = text(e, "filename", 300);
    if (const size_t slash = c.file.find_last_of("/\\"); slash != std::string::npos) c.file.erase(0, slash + 1);
    if (c.file.size() > 48) c.file.resize(48);
    c.character = text(e, "character", 32);
    c.color = text(e, "color", 24);
    c.stage_file = text(e, "stage_file", 16);
    if (c.kind == Kind::StageSkin && stage_of(c.stage_file) < 0) c.stage_file.clear();
    if (c.kind == Kind::Costume) {
      // Whose it is, and which of the disc's costumes it was made on: its file's name says (Popo's and Nana's apart).
      c.subject = subject_of(c.file);
      if (c.subject >= 0)
        for (int k = 0; k < costumes_of(c.subject); ++k) {
          const std::string n = costume_file(c.subject, k);   // "PlFxGr.dat": its first six letters
          bool same = c.file.size() >= 6;
          for (size_t i = 0; same && i < 6; ++i) same = low(c.file[i]) == low(n[i]);
          if (same) c.costume = k;
        }
      if (c.subject < 0) c.subject = subject_named(c.character);
    }
    if (c.kind == Kind::Effects) {   // "PlFc falco laser.dat", "EfFxData.dat" (Fox's and Falco's both), "Models_3.dat"
      c.subject = subject_of(c.file);
      if (c.subject < 0) c.subject = subject_named(c.character);
    }
    if (const auto s = e.find("slippi_safe"); s != e.end() && s->is_boolean()) c.slippi_safe = s->get<bool>() ? 1 : 0;
    c.size = whole(e, "size", 1, kFileMost);
    c.sha256 = text(e, "sha256", 64);
    bool hex = c.sha256.size() == 64;
    for (char h : c.sha256) hex = hex && ((h >= '0' && h <= '9') || (h >= 'a' && h <= 'f'));
    if (!hex) c.sha256.clear();
    c.downloads = (int)whole(e, "download_count", 0, 0x7FFFFFFF);
    c.pack = std::max(1, (int)whole(e, "mod_card_count", 1, 100000));
    if (const auto s = e.find("portrait_shared"); s != e.end() && s->is_boolean()) c.shared_portrait = s->get<bool>();
    c.page = address(e, "page_url");
    c.portrait = address(e, "csp_url");
    c.stock = address(e, "stock_url");
    c.preview = address(e, "preview_url");
    c.thumb = address(e, "thumbnail_url");
    c.download = address(e, "download_url");
    out.cards.push_back(std::move(c));
  }
  return true;
}

bool read_counts(const std::string& body, std::map<int, int>& by_subject, int* total, std::string* error) {
  by_subject.clear();
  const json j = json::parse(body, nullptr, false);
  if (failed(j, error)) return false;
  const auto data = j.find("data");
  if (data == j.end() || !data->is_object()) { if (error) *error = "no counts in the site's answer"; return false; }
  if (total) *total = (int)whole(j, "total", 0, 10000000);
  for (auto it = data->begin(); it != data->end(); ++it) {
    if (!it.value().is_number_integer()) continue;
    const int who = subject_named(it.key());
    const int64_t n = it.value().get<int64_t>();
    if (who >= 0 && n > 0 && n < 10000000) by_subject[who] += (int)n;
  }
  return true;
}

}  // namespace cosmetics::nucleus
