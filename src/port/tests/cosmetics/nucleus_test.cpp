// Offline check of runtime/cosmetics/nucleus.* (the site's catalog as text: no network) and file_check.* (a costume
// file read whole before the game may open it). The second half needs the user's own extracted disc files, so it is
// not part of ctest. From src/port (-static on Windows):
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/nucleus_test.cpp
//       runtime/cosmetics/{nucleus,file_check,downloads,skin,places,materials}.cpp -o nucleus_test && ./nucleus_test [model_files folder] [scratch folder]
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "downloads.h"
#include "file_check.h"
#include "nucleus.h"
#include "skin.h"

using namespace cosmetics;
namespace fs = std::filesystem;

namespace {
int g_failed = 0;
void expect(bool ok, const char* what) { if (!ok) { ++g_failed; std::printf("FAIL %s\n", what); } else std::printf("ok   %s\n", what); }

std::vector<uint8_t> read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

// The shape of the site's own answers (its developer page's example, with made-up values).
const char* kCards = R"J({"data":[
 {"id":5678,"mod_id":1234,"mod_card_count":3,"type":"costume","title":"Cool Fox Costume","description":"A red fox recolor.",
  "author":"SSBM Textures","creator":"foxfan","filename":"Pack/Fox/PlFxGr.dat/PlFxGr.dat","character":"Fox","color":"Green",
  "stage":null,"stage_file":null,"slippi_safe":true,"download_count":87,"updated_at":"2026-02-01T08:30:00.123456Z",
  "page_url":"https://ssbmnucleus.net/post/1234/cool-fox-costume",
  "thumbnail_url":"https://media.ssbmnucleus.net/posts/2026/01/post_1234/csp__thumb.webp",
  "csp_url":"https://media.ssbmnucleus.net/posts/2026/01/post_1234/csp.png",
  "stock_url":"https://media.ssbmnucleus.net/posts/2026/01/post_1234/stock.png","portrait_shared":false,"hidden_duplicate":false,
  "preview_url":null,"export_url":"https://ssbmnucleus.net/api/posts/1234/export-nucleus/5678",
  "zip_url":"https://media.ssbmnucleus.net/posts/2026/01/post_1234/files.zip",
  "download_url":"https://ssbmnucleus.net/api/public/v1/mods/1234/download?file=5678",
  "file_url":"https://media.ssbmnucleus.net/posts/2026/01/post_1234/PlFxGr.dat","size":412160,
  "sha256":"9f2c5a0e4b7d13c8e6f1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f7"},
 {"id":5679,"mod_id":1234,"type":"costume","title":"New upload\u0007 with a bell","creator":"x","filename":"PlNnAq.dat","character":"Ice Climbers (Nana)",
  "download_url":null,"size":null,"sha256":null,"slippi_safe":null,
  "page_url":"https://evil.example/post/1","csp_url":"http://ssbmnucleus.net/plain.png","stock_url":"https://media.ssbmnucleus.net.evil.example/x.png"},
 {"id":14484,"mod_id":16910,"type":"stage_skin","title":"A Final Destination","creator":"someone","filename":"GrNLaWaffle.dat",
  "stage_file":"GrNLa.dat","download_url":"https://ssbmnucleus.net/api/public/v1/mods/16910/download?file=14484","size":1262423,
  "sha256":"ac128cf6bf2ed801bfd610442a1b3bf9ff3e1fa56062d607c6a22283383c2de8"},
 {"id":1,"mod_id":2,"type":"custom_stage","title":"not ours"},
 {"id":"x","mod_id":2,"type":"costume"},
 7
],"next_cursor":"QDI","total":680})J";
}  // namespace

int main(int argc, char** argv) {
  using namespace nucleus;
  {
    Page p;
    std::string error;
    expect(read_cards(kCards, p, &error) && p.cards.size() == 3 && p.next == "QDI" && p.total == 680, "a page of cards: the three Cosmetics takes, its cursor and its total");
    const Card& a = p.cards[0];
    expect(a.id == 5678 && a.mod == 1234 && a.kind == Kind::Costume && a.file == "PlFxGr.dat" && a.subject == 2 && a.costume == 3, "a costume: its file without the pack's folders, Fox's fourth costume");
    expect(a.creator == "foxfan" && a.author == "SSBM Textures" && a.slippi_safe == 1 && a.downloads == 87 && a.size == 412160 && a.ready(), "its creator, the site's hint, its size and hash");
    const Card& b = p.cards[1];
    expect(b.subject == 26 && b.costume == 2 && !b.ready() && b.slippi_safe == -1, "a new upload without a file yet is not ready; Nana's third costume");
    expect(b.page.empty() && b.portrait.empty() && b.stock.empty(), "addresses that aren't the site's own are dropped (another host, no https, a look-alike host)");
    expect(b.title == "New upload with a bell", "a control character is taken out of a title");
    const Card& c = p.cards[2];
    expect(c.kind == Kind::StageSkin && c.stage_file == "GrNLa.dat" && stage_of(c.stage_file) == 32 && c.ready(), "a stage skin, for Final Destination");
    expect(!read_cards(R"({"error":{"code":"invalid_parameter","message":"limit must be an integer from 1 to 100"}})", p, &error) && error == "limit must be an integer from 1 to 100", "the site's refusal, in its words");
    expect(!read_cards("<html>blocked</html>", p, &error) && !read_cards("[]", p, &error) && !read_cards("{}", p, &error), "what isn't an answer is not read as one");
    std::string big = "{\"data\":[";
    for (int i = 0; i < 500; ++i) big += std::string(i ? "," : "") + "{\"id\":" + std::to_string(i + 1) + ",\"mod_id\":1,\"type\":\"costume\"}";
    expect(read_cards(big + "]}", p) && p.cards.size() == (size_t)kPageMost, "no more cards from an answer than the site sends at most");
  }
  {
    std::map<int, int> n;
    int total = 0;
    expect(read_counts(R"J({"data":{"Captain Falcon":41,"Fox":212,"Mr. Game And Watch":3,"Ice Climbers":10,"ice climbers (nana)":2,"somebody new":9,"Fox2":"x"},"total":1530})J", n, &total)
          && total == 1530 && n[0] == 41 && n[2] == 212 && n[3] == 3 && n[14] == 12 && n.size() == 4, "counts by fighter, under any of the site's spellings");
  }
  {
    Ask a;
    a.subject = 0; a.words = "red & blue  "; a.newest = true; a.limit = 500; a.cursor = "QDI=";
    expect(cards_url(a) == "https://ssbmnucleus.net/api/public/v1/cards?type=costume&character=captain-falcon&q=red%20%26%20blue&sort=newest&limit=100&cursor=QDI%3D", "a request for Captain Falcon's costumes");
    Ask s;
    s.kind = Kind::StageSkin; s.subject = 2;
    expect(cards_url(s) == "https://ssbmnucleus.net/api/public/v1/cards?type=stage_skin&limit=50" && counts_url(Kind::Costume) == "https://ssbmnucleus.net/api/public/v1/cards/counts?type=costume", "a request for stage skins has no fighter");
    expect(view_url("https://ssbmnucleus.net/api/public/v1/mods/1/download?file=2") == "https://ssbmnucleus.net/api/public/v1/mods/1/download?file=2&view=1" && view_url("https://ssbmnucleus.net/api/public/v1/mods/1/download") == "https://ssbmnucleus.net/api/public/v1/mods/1/download?view=1" && view_url("https://elsewhere.example/x").empty(), "a download that isn't counted");
    expect(subject_named("C. Falcon") == 0 && subject_named("Mr. Game & Watch") == 3 && subject_named("young-link") == 21 && subject_named("Ice Climbers (Popo)") == 14 && subject_named("Waluigi") == -1 && std::string(slug(26)) == "ice-climbers", "fighters' names");
    expect(stage_of("GrPs.usd") == 3 && stage_of("grnba.DAT") == 31 && stage_of("GrTe.dat") == -1 && std::string(stage_file_of(8)) == "GrSt.dat", "stages' files");
    expect(user_agent("1.2", "https://example.org/us") == "slippi-crt-recomp/1.2 (+https://example.org/us)" && user_agent("", "") == "slippi-crt-recomp", "the User-Agent");
    expect(own_address("https://media.ssbmnucleus.net/posts/a%20b/c.png") && !own_address("https://ssbmnucleus.net.evil.example/") && !own_address("https://user@ssbmnucleus.net/") && !own_address("https://ssbmnucleus.net/a b"), "the site's own addresses only");
  }

  {   // what a download brought is kept only when it is the card's file, and is read back only while it still is
    const fs::path scratch = fs::path(argc > 2 ? argv[2] : ".") / "nucleus_test_scratch";
    std::error_code ec;
    fs::remove_all(scratch, ec);
    downloads::open(scratch.u8string());
    const std::vector<uint8_t> bytes = {'H', 'S', 'D', 0, 1, 2, 3, 4, 5};
    Card c;
    c.id = 5; c.mod = 6; c.kind = Kind::Costume; c.title = "A costume"; c.creator = "someone"; c.file = "PlFxGr.dat"; c.subject = 2; c.costume = 3;
    c.page = "https://ssbmnucleus.net/post/6/a-costume";
    c.download = "https://ssbmnucleus.net/api/public/v1/mods/6/download?file=5";
    c.size = (int64_t)bytes.size();
    c.sha256 = downloads::sha256_of(bytes);
    expect(downloads::sha256_of({'a', 'b', 'c'}) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of \"abc\"");
    std::vector<uint8_t> other = bytes;
    other[4] = 9;
    expect(downloads::put(c, other) == downloads::Took::WrongHash && downloads::put(c, {1, 2}) == downloads::Took::WrongSize && !downloads::have(c.sha256), "another file than the card's is not kept");
    Card unready = c;
    unready.sha256.clear();
    expect(downloads::put(unready, bytes) == downloads::Took::NotACard, "nor one for a card without a hash");
    expect(downloads::put(c, bytes) == downloads::Took::Kept && downloads::put(c, bytes) == downloads::Took::Had && downloads::have(c.sha256), "the card's file is kept, once");
    downloads::open(scratch.u8string());
    downloads::Entry e;
    std::vector<uint8_t> back;
    expect(downloads::find(c.sha256, e) && e.id == 5 && e.mod == 6 && e.creator == "someone" && e.subject == 2 && e.costume == 3 && e.page == c.page && downloads::list().size() == 1, "and found again when the program starts, with its creator and page");
    expect(downloads::read(c.sha256, back) && back == bytes, "its bytes are read back");
    { std::ofstream f(scratch / "nucleus" / (c.sha256 + ".dat"), std::ios::binary | std::ios::trunc); f.write("HSD\0\1\2\3\4\6", 9); }
    expect(!downloads::read(c.sha256, back) && back.empty() && !downloads::have(c.sha256), "a file changed on the disk is not handed on, and is forgotten");
    fs::remove_all(scratch, ec);
  }

  if (argc < 2) { std::printf("%d failed (no disc files given: the file check was not run)\n", g_failed); return g_failed ? 1 : 0; }
  const fs::path disc = argv[1];
  // Every costume of the disc is one the check lets through, with its own skeleton; and each against its fighter's
  // first costume has the same joints.
  int files = 0, refused = 0, other_tree = 0, other_anims = 0, moved_files = 0;
  std::vector<uint8_t> fox;
  for (int subject = 0; subject <= 26; ++subject) {
    if (subject == 3) continue;       // Mr. Game & Watch has one costume file, checked as any other below
    DatFile first;
    for (int k = 0; k < costumes_of(subject); ++k) {
      const std::string name = costume_file(subject, k);
      std::vector<uint8_t> bytes = read(disc / name);
      if (bytes.empty()) continue;
      if (name == "PlFxNr.dat") fox = bytes;
      DatFile f;
      if (!f.load(bytes)) { ++refused; std::printf("     %s does not load\n", name.c_str()); continue; }
      if (k == 0) first.load(bytes);
      ++files;
      const check::Costume self = check::costume(f, f);
      if (!self.wearable() || self.moved) { ++refused; std::printf("     %s: %s\n", name.c_str(), self.why.c_str()); continue; }
      const check::Costume other = check::costume(f, first);
      if (!other.opens) ++other_anims;   // read, but its texture animations are its own (another costume's eyes)
      else if (!other.same_tree) ++other_tree;
      else if (other.moved) ++moved_files;
    }
  }
  std::printf("     %d costume files, %d refused; against their fighter's first costume: %d with other joints, %d with joints placed differently, %d with texture animations of their own\n", files, refused, other_tree, moved_files, other_anims);
  expect(files >= 100 && refused == 0, "every costume on the disc opens and has its own skeleton");
  expect(other_tree == 0, "every costume has its fighter's joints");

  // A broken file is refused, or read without harm: never a crash, never a read outside it. Fox's costume with
  // words overwritten all over it, many times; and cut short.
  if (!fox.empty()) {
    DatFile good;
    good.load(fox);
    uint32_t seed = 12345;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    int let_through = 0, runs = 0;
    for (int round = 0; round < 4000; ++round, ++runs) {
      std::vector<uint8_t> b = fox;
      const int hits = 1 + (int)(rnd() % 4);
      for (int h = 0; h < hits; ++h) {
        const size_t at = 0x20 + (rnd() % (b.size() - 0x24)) / 4 * 4;
        const uint32_t kind = rnd() % 4, v = kind == 0 ? 0xFFFFFFFFu : kind == 1 ? rnd() : kind == 2 ? (uint32_t)(rnd() % b.size()) : 0;
        b[at] = (uint8_t)(v >> 24); b[at + 1] = (uint8_t)(v >> 16); b[at + 2] = (uint8_t)(v >> 8); b[at + 3] = (uint8_t)v;
      }
      DatFile f;
      if (f.load(b) && check::costume(f, good).opens) ++let_through;
    }
    for (size_t cut : {(size_t)0x10, (size_t)0x20, (size_t)0x40, fox.size() / 2, fox.size() - 4}) {
      DatFile f;
      std::vector<uint8_t> b(fox.begin(), fox.begin() + (std::ptrdiff_t)cut);
      if (f.load(b)) check::costume(f, good);
      ++runs;
    }
    // The file's own header with wild numbers.
    for (int k = 0; k < 64; ++k, ++runs) {
      std::vector<uint8_t> b = fox;
      for (int i = 0; i < 4; ++i) b[4 + 4 * (rnd() % 5) + (rnd() % 4)] = (uint8_t)rnd();
      DatFile f;
      if (f.load(b)) check::costume(f, good);
    }
    std::printf("     %d broken files read, %d of them still a costume (the damage was in a picture or a number)\n", runs, let_through);
    expect(true, "broken files are read without a crash");
    // What must be refused, each on its own.
    auto broken = [&](size_t at, uint32_t v, const char* what) {
      std::vector<uint8_t> b = fox;
      b[at] = (uint8_t)(v >> 24); b[at + 1] = (uint8_t)(v >> 16); b[at + 2] = (uint8_t)(v >> 8); b[at + 3] = (uint8_t)v;
      DatFile f;
      const bool refused_it = !f.load(b) || !check::costume(f, good).opens;
      expect(refused_it, what);
    };
    uint32_t root = 0;
    for (const auto& r : good.roots()) if (r.first.find("matanim") == std::string::npos) { root = r.second; break; }
    uint32_t child = 0;
    good.pointer(root + 8, &child);
    broken(0x20 + root + 8, good.size() + 0x1000, "a joint's child outside the file is refused");
    broken(0x20 + child + 8, root, "a skeleton that loops back is refused");
    broken(0x20 + good.pointers()[good.pointers().size() / 2], good.size() - 2, "a pointer to the file's last bytes is refused where a structure must fit");
  }
  std::printf("%d failed\n", g_failed);
  return g_failed ? 1 : 0;
}
