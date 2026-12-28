// Offline check of runtime/cosmetics/nucleus_net.* and nucleus_install.*: the network is this test's own (it answers
// as the site does), so nothing leaves the PC. Needs the user's own extracted disc files; not part of ctest. From
// src/port (-static on Windows):
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/nucleus_net_test.cpp
//       runtime/cosmetics/{nucleus,nucleus_net,nucleus_install,file_check,downloads,store,skin,places,materials,match,pictures,sheik_portrait,portrait_pose}.cpp
//       -o nucleus_net_test && ./nucleus_net_test <model_files folder> <scratch folder> [a costume file from the site, for Fox's green]
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "downloads.h"
#include "file_check.h"
#include "match.h"
#include "nucleus_net.h"
#include "store.h"

using namespace cosmetics;
using namespace cosmetics::nucleus;
namespace fs = std::filesystem;

namespace {
int g_failed = 0;
void expect(bool ok, const char* what) { if (!ok) { ++g_failed; std::printf("FAIL %s\n", what); } else std::printf("ok   %s\n", what); }
std::vector<uint8_t> read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}); }
fs::path g_disc;
bool disc(const char* name, std::vector<uint8_t>& out) { out = read(g_disc / name); return !out.empty(); }

std::string card_json(int64_t id, const std::string& file, const std::string& character, const std::vector<uint8_t>& bytes, const char* type = "costume") {
  return "{\"id\":" + std::to_string(id) + ",\"mod_id\":77,\"type\":\"" + type + "\",\"title\":\"Card " + std::to_string(id) + "\",\"creator\":\"someone\",\"filename\":\"" + file +
         "\",\"character\":\"" + character + "\",\"download_count\":5,\"page_url\":\"https://ssbmnucleus.net/post/77/x\",\"csp_url\":\"https://media.ssbmnucleus.net/p/" + std::to_string(id) +
         ".png\",\"download_url\":\"https://ssbmnucleus.net/api/public/v1/mods/77/download?file=" + std::to_string(id) + "\",\"size\":" + std::to_string(bytes.size()) +
         ",\"sha256\":\"" + downloads::sha256_of(bytes) + "\"}";
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) { std::printf("nucleus_net_test <model_files folder> <scratch folder> [a real costume for PlFxGr]\n"); return 2; }
  g_disc = argv[1];
  const fs::path scratch = fs::path(argv[2]) / "nucleus_net_test";
  std::error_code ec;
  fs::remove_all(scratch, ec);
  store::open(scratch.u8string());
  downloads::open(scratch.u8string());

  std::vector<uint8_t> fox = argc > 3 ? read(argv[3]) : std::vector<uint8_t>(), marth, falco;
  if (fox.empty()) disc("PlFxGr.dat", fox);
  disc("PlMsRe.dat", marth); disc("PlFcNr.dat", falco);
  std::vector<uint8_t> other = fox;
  other[other.size() / 2] ^= 0x55;    // what the site lists for card 3, but card 3's download brings `fox`: another file

  std::mutex mx;
  std::vector<std::string> asked;
  bool down = false, agent_ok = true;
  net::start([&](const std::string& url, const std::vector<std::string>& headers, size_t) {
    net::Reply r;
    std::lock_guard<std::mutex> lock(mx);
    asked.push_back(url);
    bool agent = false;
    for (const std::string& h : headers) agent = agent || h == "User-Agent: slippi-crt-recomp/test (+contact)";
    agent_ok = agent_ok && agent;
    if (down) return r;
    r.status = 200;
    if (url.find("/cards/counts") != std::string::npos) r.body = "{\"data\":{\"Fox\":3,\"Marth\":1},\"total\":4}";
    else if (url.find("/cards?") != std::string::npos && url.find("character=fox") != std::string::npos) {
      if (url.find("cursor=") == std::string::npos) r.body = "{\"data\":[" + card_json(1, "Pack/PlFxGr.dat", "Fox", fox) + "," + card_json(2, "PlFxNr-as-marth.dat", "Fox", marth) + "],\"next_cursor\":\"QDI\",\"total\":3}";
      else r.body = "{\"data\":[" + card_json(3, "PlFxGr.dat", "Fox", other) + "],\"next_cursor\":null,\"total\":3}";
    } else if (url.find("/cards?") != std::string::npos) { r.status = 400; r.body = "{\"error\":{\"code\":\"invalid_parameter\",\"message\":\"no such fighter\"}}"; }
    else if (url.find("download?file=1") != std::string::npos || url.find("download?file=3") != std::string::npos) r.body.assign(fox.begin(), fox.end());
    else if (url.find("download?file=2") != std::string::npos) r.body.assign(marth.begin(), marth.end());
    else if (url.find("/p/1.png") != std::string::npos) r.body = "PNGBYTES";
    else r.status = 404;
    return r;
  }, user_agent("test", "contact"), disc);

  Ask a;
  a.subject = 2;
  expect(net::cards(a, 12).state == net::State::Waiting, "a list is asked for, and waited for");
  net::wait_idle();
  net::Cards c = net::cards(a, 12);     // fewer than wanted, and the site has more: the next page is asked
  net::wait_idle();
  c = net::cards(a, 12);
  expect(c.state == net::State::Ready && c.cards.size() == 3 && c.total == 3 && !c.more && c.cards[0].id == 1 && c.cards[2].id == 3, "both pages come, in order");
  { std::lock_guard<std::mutex> lock(mx); expect(asked.size() == 2 && asked[1].find("cursor=QDI") != std::string::npos && agent_ok, "two requests, the second with the cursor, each with the User-Agent"); }
  net::cards(a, 12); net::cards(a, 12);
  net::wait_idle();
  { std::lock_guard<std::mutex> lock(mx); expect(asked.size() == 2, "a list that is here is not asked for again"); }
  net::counts(Kind::Costume);
  net::wait_idle();
  const net::Counts n = net::counts(Kind::Costume);
  expect(n.state == net::State::Ready && n.total == 4 && n.by_subject.at(2) == 3 && n.by_subject.at(9) == 1, "counts by fighter");
  expect(!net::picture(c.cards[0].portrait) && !net::picture("https://elsewhere.example/x.png"), "a picture is asked for; another host's is not");
  net::wait_idle();
  const auto pic = net::picture(c.cards[0].portrait);
  expect(pic && std::string(pic->begin(), pic->end()) == "PNGBYTES", "and is here the next time");
  Ask bad;
  bad.subject = 9;
  net::cards(bad, 12);
  net::wait_idle();
  expect(net::cards(bad, 12).state == net::State::Failed && net::cards(bad, 12).error == "no such fighter", "the site's refusal, in its words");

  // A download: kept, checked, and an added costume of Fox's.
  net::download(c.cards[0]);
  expect(net::download_of(c.cards[0].sha256).state == net::State::Waiting, "a download is waited for");
  net::wait_idle();
  net::Download d = net::download_of(c.cards[0].sha256);
  for (const Line& l : d.result.lines) std::printf("       %d %s\n", (int)l.tone, l.text.c_str());
  Skin worn;
  expect(d.state == net::State::Ready && d.result.worn && d.result.skin.slot == 1 && d.result.skin.subject == 2 && d.result.skin.costume == 3 && d.result.skin.source.sha256 == c.cards[0].sha256
         && downloads::have(c.cards[0].sha256) && store::skin_in_use(false, 2, store::slot_place(1), worn) && worn.id == d.result.skin.id && d.result.lines.back().text == "Now Fox's costume 5.",
         "it is kept, passes the check and is Fox's costume 5, in use");
  size_t before = 0;
  { std::lock_guard<std::mutex> lock(mx); before = asked.size(); }
  net::download(c.cards[0]);
  net::wait_idle();
  d = net::download_of(c.cards[0].sha256);
  { std::lock_guard<std::mutex> lock(mx); expect(asked.size() == before && d.state == net::State::Ready && d.result.worn && d.result.skin.id == worn.id && store::list(false, 2).size() == 1, "asked for again: not fetched twice, not made twice"); }
  // Marth's file under Fox's name: kept (it is the card's file), but not worn.
  net::download(c.cards[1]);
  net::wait_idle();
  d = net::download_of(c.cards[1].sha256);
  for (const Line& l : d.result.lines) std::printf("       %d %s\n", (int)l.tone, l.text.c_str());
  expect(d.state == net::State::Ready && !d.result.worn && !d.result.wearable && store::list(false, 2).size() == 1, "a file that isn't a Fox costume is not worn");
  // Another file than the one the site lists: not kept.
  net::download(c.cards[2]);
  net::wait_idle();
  d = net::download_of(c.cards[2].sha256);
  expect(d.state == net::State::Failed && !downloads::have(c.cards[2].sha256) && d.error.find("not the file the site lists") != std::string::npos, "what arrives with another fingerprint is not kept");
  // No network.
  { std::lock_guard<std::mutex> lock(mx); down = true; }
  Ask f;
  f.subject = 20;
  net::cards(f, 12);
  net::wait_idle();
  expect(net::cards(f, 12).state == net::State::Failed && net::cards(f, 12).error == "Can't reach SSBM Nucleus.", "no network: said so");
  { std::lock_guard<std::mutex> lock(mx); down = false; }
  net::again(f);
  net::wait_idle();
  expect(net::cards(f, 12).state == net::State::Failed && net::cards(f, 12).error == "no such fighter", "and tried again when asked");
  expect(look(c.cards[0], disc).worn && look(c.cards[0], disc).lines.size() == 4, "what was downloaded before shows its result again");
  // Another player's costume made on a file of the site's: fetched as one only shown, kept by its hash.
  {
    Skin theirs;
    theirs.subject = 9; theirs.costume = 1; theirs.slot = 1; theirs.name = "Theirs";
    theirs.source = {downloads::sha256_of(marth), 2, 1};
    downloads::remove(theirs.source.sha256);
    size_t before = 0;
    { std::lock_guard<std::mutex> lock(mx); before = asked.size(); }
    net::want(theirs); net::want(theirs);
    net::wait_idle();
    std::lock_guard<std::mutex> lock(mx);
    expect(asked.size() == before + 1 && asked.back() == "https://ssbmnucleus.net/api/public/v1/mods/1/download?file=2&view=1" && downloads::have(theirs.source.sha256) && store::list(false, 9).empty(), "another player's costume file is fetched once, uncounted, kept, and not made a costume of ours");
    Skin lie = theirs;
    lie.source = {std::string(64, 'a'), 1, 1};   // file 1 is Fox's: not the hash it names
    net::want(lie);
  }
  net::wait_idle();
  expect(!downloads::have(std::string(64, 'a')), "a file that isn't the one the skin names is not kept");
  // ---- a stage skin: Battlefield's own file with one picture changed stands in for a download.
  {
    std::vector<uint8_t> bf, changed;
    disc("GrNBa.dat", bf);
    changed = bf;
    DatFile f;
    f.load(bf);
    uint32_t pic = 0, bytes = 0;
    for (const Part& p : scan_stage(f, "GrNBa.dat")) for (const Surface& x : p.surfaces) if (!pic && x.kind == Surface::Texture && !x.pictures.empty() && x.pictures[0].bytes >= 64) { pic = x.pictures[0].at; bytes = 64; }
    for (uint32_t i = 0; i < bytes; ++i) changed[0x20 + pic + i] ^= 0x5A;
    match::Hooks hooks;
    hooks.disc_file = disc;
    hooks.wearer = [](int) { return match::Wearer{}; };
    match::set_hooks(hooks);
    Card c;
    c.id = 900; c.mod = 901; c.kind = Kind::StageSkin; c.title = "A Battlefield"; c.creator = "someone"; c.file = "GrNBa-new.dat"; c.stage_file = "GrNBa.dat";
    c.download = "https://ssbmnucleus.net/api/public/v1/mods/901/download?file=900";
    c.size = (int64_t)changed.size(); c.sha256 = downloads::sha256_of(changed);
    expect(pic && match::stage_copy("GrNBa.dat", match::Wearer{}, true).empty(), "a stage with no downloaded skin: the disc's own is loaded");
    expect(downloads::put(c, changed) == downloads::Took::Kept, "the stage skin's file is kept");
    const Installed in = install(c, disc);
    for (const Line& l : in.lines) std::printf("       %d %s\n", (int)l.tone, l.text.c_str());
    Skin worn, back;
    expect(in.worn && in.skin.stage && in.skin.subject == 31 && store::skin_in_use(true, 31, 0, worn) && worn.id == in.skin.id && from_json(to_json(worn), back) && back.source.sha256 == c.sha256 && back.stage, "it passes, is Battlefield's look, and its saved form keeps where it came from");
    match::prepare(); match::wait();
    const std::vector<uint8_t> merged = match::stage_copy("/GrNBa.dat", match::Wearer{}, true);
    DatFile m;
    uint32_t head = 0, groups = 0, joint = 0;
    const uint32_t dsize = f.size(), base = (dsize + 31u) & ~31u;
    expect(!merged.empty() && m.load(merged) && m.size() == base + dsize && m.root("map_head", &head) && m.pointer(head + 8, &groups) && m.pointer(groups, &joint) && joint >= base, "the file the game is given: the disc's, with the other's data after it, and the first part pointing into that");
    int differ = 0;
    for (uint32_t i = 0; i < dsize; ++i) differ += merged[0x20 + i] != bf[0x20 + i];
    bool look = merged.size() > 0x20 + base + pic + bytes;
    for (uint32_t i = 0; look && i < bytes; ++i) look = merged[0x20 + base + pic + i] == changed[0x20 + pic + i];
    std::printf("       %d bytes of the disc's part changed (pointers), %zu KB\n", differ, merged.size() / 1024);
    expect(differ > 0 && differ <= 16 * 8 && look, "only pointers of the disc's part changed, and the changed picture is in the part the stage now draws");
    const check::Stage again = check::stage(merged, bf, check::StageRules{31, true});
    expect(again.wearable() && again.taken == check::stage(changed, bf, check::StageRules{31, true}).taken, "the made file is itself sound (read as a download would be)");
    Card wrong = c;
    wrong.id = 902; wrong.size = (int64_t)fox.size(); wrong.sha256 = downloads::sha256_of(fox);
    downloads::put(wrong, fox);
    const Installed no = install(wrong, disc);
    expect(!no.worn && !no.wearable, "a costume's file offered as a stage skin is not worn");
    // Damaged copies: refused or taken, never a crash, and what is made still loads.
    uint32_t seed = 4242;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    int made = 0;
    for (int k = 0; k < 600; ++k) {
      std::vector<uint8_t> b = bf, out;
      for (int h = 0; h < 1 + (int)(rnd() % 4); ++h) { const size_t at = 0x20 + (rnd() % (b.size() - 0x24)) / 4 * 4; const uint32_t v = rnd() % 3 == 0 ? 0xFFFFFFFFu : rnd() % b.size(); b[at] = (uint8_t)(v >> 24); b[at + 1] = (uint8_t)(v >> 16); b[at + 2] = (uint8_t)(v >> 8); b[at + 3] = (uint8_t)v; }
      if (k % 50 == 0) b.resize(0x20 + rnd() % (b.size() - 0x20));
      const check::Stage st = check::stage(b, bf, check::StageRules{k % 2 ? 31 : -1, k % 3 != 0}, &out);
      DatFile o;
      if (st.wearable()) { ++made; if (!o.load(out)) { expect(false, "a made file loads"); break; } }
    }
    std::printf("       600 damaged stage files read, %d still gave a file\n", made);
  }
  net::stop();
  fs::remove_all(scratch, ec);
  std::printf("%d failed\n", g_failed);
  return g_failed ? 1 : 0;
}
