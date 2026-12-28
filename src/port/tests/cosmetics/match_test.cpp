// Offline check of runtime/cosmetics/match.*: skins put over files as a game would have them in memory, taken off again
// by the next match, two ports on one costume, another player's, and a file that isn't the disc's. Needs the user's own
// extracted disc files, so it is not part of ctest. From src/port (-static on Windows):
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/match_test.cpp
//       runtime/cosmetics/{skin,places,materials,store,match,pictures,sheik_portrait,portrait_pose,nucleus,downloads,file_check}.cpp -o match_test && ./match_test <model_files folder> <scratch folder>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "downloads.h"
#include "match.h"
#include "nucleus.h"
#include "store.h"

using namespace cosmetics;
namespace {
std::string g_folder;
int g_failed = 0;
void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); g_failed += !ok; }
bool disc(const char* name, std::vector<uint8_t>& out) {   // the folder's file system ignores case, as the disc's lookup does
  std::ifstream f(g_folder + "/" + name, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return !out.empty();
}
struct InGame { std::string name; std::vector<uint8_t> bytes, disc; uint32_t root = 0;
  explicit InGame(const char* n) : name(n) { ::disc(n, bytes); disc = bytes; DatFile f; if (f.load(bytes)) root = f.roots()[0].second; }
  int differ() const { int n = 0; for (size_t i = 0; i < bytes.size(); ++i) n += bytes[i] != disc[i]; return n; }
  match::Loaded loaded(int port, int kind, int costume, bool from_root) {
    match::Loaded l; l.name = name; l.data = bytes.data() + 0x20 + (from_root ? root : 0); l.from_root = from_root; l.port = port; l.kind = kind; l.costume = costume; return l; }
};
Skin red(bool stage, int subject, int costume, const char* file, Rgb to) {
  Skin s; s.id = store::new_id(); s.name = "Test"; s.stage = stage; s.subject = subject; s.costume = costume;
  std::vector<uint8_t> b; DatFile f;
  if (!disc(file, b) || !f.load(b)) return s;
  const std::string n = file;
  const auto parts = stage ? scan_stage(f, n) : n.size() == 8 ? scan_fighter(f, n, subject == 3 ? 24 : 0, costume) : scan_costume(f, n);
  for (const Part& p : parts) {
    Edit e; e.file = n; e.part = p.joint; e.whole = true;
    for (Rgb c : colours_of(f, p.surfaces)) e.colours.push_back({c, to});
    s.edits.push_back(e);
  }
  return s;
}
}  // namespace
int main(int argc, char** argv) {
  if (argc < 3) { std::printf("match_test <model_files> <scratch folder>\n"); return 2; }
  g_folder = argv[1];
  std::filesystem::remove_all(std::string(argv[2]) + "/match_test");
  store::open(std::string(argv[2]) + "/match_test");
  match::Wearer who[6];
  match::Hooks h;
  h.disc_file = disc;
  h.wearer = [&](int port) { return port < 0 ? match::Wearer{} : who[port]; };
  h.log = [](const std::string& s) { std::printf("       %s\n", s.c_str()); };
  match::set_hooks(h);

  InGame fox("PlFxNr.dat"), fxd("PlFx.dat"), bf("GrNBa.dat"), other("PlFxNr.dat"), gw("PlGwNr.dat"), gwd("PlGw.dat");
  match::stage(bf.loaded(-1, -1, 0, false));
  match::fighter(fox.loaded(0, 1, 0, false), fxd.loaded(0, 1, 0, true));
  check(!fox.differ() && !fxd.differ() && !bf.differ(), "no skin: nothing written");

  Skin s = red(false, 2, 0, "PlFxNr.dat", {255, 0, 0});
  const Skin blaster = red(false, 2, 0, "PlFx.dat", {0, 255, 0});
  s.edits.insert(s.edits.end(), blaster.edits.begin(), blaster.edits.end());
  const Skin g = red(true, 31, 0, "GrNBa.dat", {0, 0, 255}), w = red(false, 3, 2, "PlGw.dat", {255, 0, 255});
  store::save(s); store::save(g); store::save(w);
  store::use(false, 2, 0, s.id); store::use(true, 31, 0, g.id); store::use(false, 3, 2, w.id);
  match::prepare(); match::wait();
  const auto t0 = std::chrono::steady_clock::now();
  match::stage(bf.loaded(-1, -1, 0, false));
  match::fighter(fox.loaded(0, 1, 0, false), fxd.loaded(0, 1, 0, true));
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("       a match's load: %.2f ms\n", ms);
  check(fox.differ() > 1000 && fxd.differ() > 100 && bf.differ() > 1000, "in use: the costume, its article and the stage wear it");
  check(!std::memcmp(fox.bytes.data(), fox.disc.data(), 0x20), "the header stays");
  match::fighter(gw.loaded(1, 24, 1, false), gwd.loaded(1, 24, 1, true));
  check(!gwd.differ(), "Mr. Game & Watch in another costume: nothing");
  match::fighter(gw.loaded(2, 24, 2, false), gwd.loaded(2, 24, 2, true));
  check(gwd.differ() > 0, "in the skin's: his colours");

  // The game kept the files; the skin is out of use.
  store::use(false, 2, 0, ""); store::use(true, 31, 0, "");
  match::stage(bf.loaded(-1, -1, 0, false));
  match::fighter(fox.loaded(0, 1, 0, false), fxd.loaded(0, 1, 0, true));
  check(!fox.differ() && !fxd.differ() && !bf.differ(), "out of use: the disc's bytes are back, every one");

  // Port 1 another player with a skin, port 2 this player without, then with.
  who[0] = {match::Wearer::Other, "them"};
  match::put_player("them", {red(false, 2, 0, "PlFxNr.dat", {0, 255, 255})}); match::wait();
  match::stage({});
  match::fighter(fox.loaded(0, 1, 0, false), fxd.loaded(0, 1, 0, true));
  const std::vector<uint8_t> theirs = fox.bytes;
  check(fox.differ() > 1000 && !fxd.differ(), "another player's skin on their port");
  store::use(false, 2, 0, s.id);
  match::fighter(fox.loaded(1, 1, 0, false), fxd.loaded(1, 1, 0, true));
  check(fox.differ() > 1000 && fox.bytes != theirs && fxd.differ(), "the same costume: this player's own comes first");
  std::vector<uint8_t> file, red_file, own;
  disc("PlFxNr.dat", file); red_file = own = file;
  match::paint("PlFxNr.dat", red_file, false, 1, 0, 0, 2, {match::Wearer::Other, "them"});
  check(red_file == theirs, "the same skin over a whole file (the small window): the game's bytes");
  match::paint("PlFxNr.dat", own, false, 1, 0, 0, 2, {match::Wearer::Nobody, ""}); match::paint("PlCo.dat", own, false, 1, 0, 0, 2, {match::Wearer::Other, "them"});
  check(own == file, "nobody's, or another file: as on the disc");
  who[0].who = who[1].who = match::Wearer::Nobody;
  match::stage({});
  match::fighter(fox.loaded(0, 1, 0, false), fxd.loaded(0, 1, 0, true));
  check(!fox.differ() && !fxd.differ(), "nobody's: as on the disc");

  who[1].who = match::Wearer::Mine;
  other.bytes[3] ^= 1; other.disc = other.bytes;
  match::stage({});
  match::fighter(other.loaded(1, 1, 0, false), fxd.loaded(1, 1, 0, true));
  check(!other.differ(), "a file that isn't the disc's is left alone");

  // Costumes a player adds: a number of their own, a copy of the file with the skin in it, pictures.
  who[1].who = match::Wearer::Mine;
  const match::Wearer me = who[1], nobody{match::Wearer::Nobody, ""}, them{match::Wearer::Other, "them"};
  Skin add = red(false, 0, 5, "PlCaBu.dat", {0, 200, 0});
  add.slot = store::free_slot(0);
  check(add.slot == 1 && store::save(add) && store::use(false, 0, store::place_of(add), add.id) && store::free_slot(0) == 2, "an added costume takes the first free number");
  check(store::in_use(false, 0, 5).empty() && store::in_use(false, 0, store::slot_place(1)) == add.id, "and no vanilla costume's place");
  match::prepare(); match::wait();
  check(match::slots(0, me) == 1 && !match::slots(0, nobody) && !match::slots(0, them), "only who has it has it");
  check(match::base_costume(0, 1, me) == 5 && match::base_costume(0, 2, me) == -1 && match::base_costume(0, 1, nobody) == -1 && match::base_costume(0, 99, me) == -1, "the costume it is made on; else none (neutral)");
  const std::vector<uint8_t> off = match::costume_copy(0, 1, me, false), on = match::costume_copy(0, 1, me, true);
  std::vector<uint8_t> blue, neutral;
  disc("PlCaBu.usd", blue) || disc("PlCaBu.dat", blue); disc("PlCaNr.usd", neutral) || disc("PlCaNr.dat", neutral);
  check(off.size() == blue.size() && off != blue && on.size() == blue.size(), "its file: the base's, in the skin's colors");
  DatFile fo, fn, fb, fz; std::vector<Write> d1, d2;
  fo.load(off); fn.load(on); fb.load(blue); fz.load(neutral);
  auto same_bones = [](const DatFile& x, const DatFile& y) { std::vector<Write> w; if (!skeleton_of(x, y, w)) return false;
    for (const Write& k : w) if (std::memcmp(y.bytes(k.at, (uint32_t)k.bytes.size()), k.bytes.data(), k.bytes.size())) return false; return true; };
  check(same_bones(fb, fo) && !same_bones(fz, fo), "offline: the base's own skeleton");
  check(same_bones(fz, fn), "online: neutral's skeleton, as everyone else has it");
  check(match::costume_copy(0, 1, nobody, true).empty() && match::costume_copy(0, 3, me, true).empty(), "nobody's: no file");
  const auto icon = match::picture(Which::Stock, 0, 5, 1, me), again = match::picture(Which::Stock, 0, 5, 1, me), door = match::picture(Which::Portrait, 0, 5, 1, me);
  check(icon && icon == again && icon->texels.size() == (size_t)icon->width * icon->height * 2 && door && door->width == 136 && door->height == 188, "its icon and portrait, made once");
  check(!match::picture(Which::Stock, 0, 5, 0, me) && !match::picture(Which::Stock, 0, 5, 1, nobody), "not the vanilla costume's, nor another's");
  match::put_player("them", {add}); match::wait();
  check(match::base_costume(0, 1, them) == 5 && match::costume_copy(0, 1, them, true) == on, "another player's, once it came");
  add.slot = 0;
  store::save(add);
  check(store::in_use(false, 0, 5) == add.id && store::in_use(false, 0, store::slot_place(1)).empty(), "made to replace a costume: it stays in use there");
  // Sheik's portrait: made from her model in the background, a skin's colours in it, one a costume.
  check(!match::picture(Which::Portrait, 19, 0, 0, nobody), "Sheik's portrait: not there at once");
  match::wait();
  const auto sheik = match::picture(Which::Portrait, 19, 0, 0, nobody);
  check(sheik && sheik->width == 136 && sheik->height == 188 && sheik == match::picture(Which::Portrait, 19, 0, 0, me), "then it is, and it is made once");
  check(!match::picture(Which::Portrait, 18, 3, 0, nobody), "Zelda's is the disc's");
  match::wait();
  const auto green = match::picture(Which::Portrait, 19, 3, 0, nobody);
  check(green && green->texels != sheik->texels, "and asking for Zelda's has made Sheik's in her costume");
  const Skin dyed = red(false, 19, 0, "PlSkNr.dat", {200, 30, 30});
  match::put_player("them", {dyed});
  match::picture(Which::Portrait, 19, 0, 0, them); match::wait();
  const auto worn = match::picture(Which::Portrait, 19, 0, 0, them);
  check(worn && worn->texels != sheik->texels && worn->key != sheik->key, "another player's skin of hers");
  // A costume made on a file from SSBM Nucleus (Skin::source): that file is the added costume's, once it is on this PC
  // and has been found to be a costume of the fighter's. Marth's red costume stands in for the download.
  {
    std::vector<uint8_t> file, plain, fox;
    disc("PlMsRe.usd", file) || disc("PlMsRe.dat", file); disc("PlMsNr.usd", plain) || disc("PlMsNr.dat", plain); disc("PlFxNr.usd", fox) || disc("PlFxNr.dat", fox);
    downloads::open(std::string(argv[2]) + "/match_test");
    auto card = [](const std::vector<uint8_t>& bytes, int64_t id) {
      nucleus::Card c;
      c.id = id; c.mod = 7; c.title = "Downloaded"; c.creator = "someone"; c.file = "PlMsRe.dat"; c.subject = 9; c.costume = 1;
      c.download = "https://ssbmnucleus.net/api/public/v1/mods/7/download?file=" + std::to_string(id);
      c.size = (int64_t)bytes.size(); c.sha256 = downloads::sha256_of(bytes);
      return c;
    };
    const nucleus::Card c = card(file, 5), wrong = card(fox, 6);
    Skin s;
    s.id = "dl"; s.name = "Downloaded"; s.subject = 9; s.costume = 1; s.slot = 1; s.source = {c.sha256, c.id, c.mod};
    const match::Wearer dl{match::Wearer::Other, "dl"};
    match::put_player("dl", {s}); match::wait();
    check(match::slots(9, dl) == 1 && match::costume_copy(9, 1, dl, false).empty(), "a costume made on a download that isn't on this PC: no file (neutral)");
    check(downloads::put(c, file) == downloads::Took::Kept && match::costume_copy(9, 1, dl, false) == file, "once it is: offline, the file as it came");
    const std::vector<uint8_t> online = match::costume_copy(9, 1, dl, true);
    DatFile fo2, fp;
    fo2.load(online); fp.load(plain);
    check(online.size() == file.size() && same_bones(fp, fo2), "online: with neutral's skeleton");
    Skin back;
    check(from_json(to_json(s), back) && back.source.sha256 == c.sha256 && back.source.id == 5 && back.source.mod == 7 && back.slot == 1, "its saved form keeps where it came from");
    std::string text = to_json(s);
    text.replace(text.find("\"slot\":1"), 8, "\"slot\":0");
    check(!from_json(text, back), "a download can't take a vanilla costume's place");
    Skin other = s;
    other.id = "dl2"; other.source = {wrong.sha256, wrong.id, wrong.mod};
    match::put_player("dl", {other}); match::wait();
    check(downloads::put(wrong, fox) == downloads::Took::Kept && match::costume_copy(9, 1, dl, false).empty(), "a file that isn't a costume of that fighter's is not worn");
    match::put_player("dl", {});
  }
  // The Reflector: Fox and Falco share its file, so a player whose skin colours it has a copy of the file for themselves.
  {
    std::vector<uint8_t> b, plain;
    DatFile f;
    disc("EfFxData.dat", plain);
    b = plain;
    check(f.load(b) && scan_effects(f, "EfFxData.dat").size() == 6, "the Reflector's three models, Fire Fox's two and the Blaster's flash");
    auto shine = [&](int subject, const char* costume, Rgb to) {
      Skin sk = red(false, subject, 0, costume, {40, 40, 40});
      for (const Part& p : scan_effects(f, "EfFxData.dat")) {
        Edit e; e.file = "EfFxData.dat"; e.part = p.joint; e.whole = true;
        for (Rgb c : colours_of(f, p.surfaces)) e.colours.push_back({c, to});
        sk.edits.push_back(e);
      }
      return sk;
    };
    {   // and such a skin can be saved: its saved form reads back (it names the effect file, which only Fox and Falco may)
      Skin was = shine(2, "PlFxNr.dat", {255, 0, 0}), back, mario = was, stage = was;
      was.id = "a";
      check(from_json(to_json(was), back) && back.edits.size() == was.edits.size() && back.edits.back().file == "EfFxData.dat", "a skin with a Reflector's colours is read back from its saved form");
      was.subject = 20;
      check(from_json(to_json(was), back), "Falco's too");
      mario.subject = 0;
      check(!from_json(to_json(mario), back), "another fighter's skin can't name the effect file");
      stage.stage = true; stage.subject = 2;
      check(!from_json(to_json(stage), back), "nor a stage's");
    }
    match::put_player("them", {shine(2, "PlFxNr.dat", {255, 0, 0}), red(false, 20, 0, "PlFcNr.dat", {0, 0, 255})});
    match::put_player("other", {shine(2, "PlFxNr.dat", {0, 255, 0})});
    const match::Wearer other{match::Wearer::Other, "other"};
    const std::vector<uint8_t> theirs = match::effect_copy(2, 0, 0, them), others = match::effect_copy(2, 0, 0, other);
    check(theirs.size() == plain.size() && theirs != plain, "a Fox with a red Reflector has a copy of the file");
    check(others.size() == plain.size() && others != plain && others != theirs, "another Fox's green one is another copy");
    check(match::effect_copy(20, 0, 0, them).empty(), "a Falco whose skin leaves it has the disc's");
    check(match::effect_copy(2, 1, 0, them).empty() && match::effect_copy(2, 0, 0, nobody).empty() && match::effect_copy(8, 0, 0, them).empty(),
          "so has another costume, a player without a skin, a fighter without such a file");
    // Only the Reflector's colours differ, and they are the skin's: its held model's are in its draws (the blue ones red).
    DatFile t;
    std::vector<uint8_t> copy = theirs;
    size_t differ = 0;
    for (size_t i = 0; i < plain.size(); ++i) differ += plain[i] != theirs[i];
    bool reds = t.load(copy);
    if (reds) for (Rgb c : colours_of(t, scan_effects(t, "EfFxData.dat")[0].surfaces)) reds = reds && c.r > 200 && c.g < 60 && c.b < 60;
    check(reds && differ > 0 && differ < 20000, "the copy's Reflector is red, and little of the file changed");
  }
  std::printf("%d failed\n", g_failed);
  return g_failed != 0;
}
