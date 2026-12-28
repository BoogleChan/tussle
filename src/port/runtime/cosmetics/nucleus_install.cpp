// Cosmetics, module nucleus_install: see nucleus_install.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "nucleus_install.h"

#include "downloads.h"
#include "file_check.h"
#include "store.h"

namespace cosmetics::nucleus {
namespace {

constexpr const char* kFighters[27] = {"Captain Falcon", "Donkey Kong", "Fox", "Mr. Game & Watch", "Kirby", "Bowser", "Link", "Luigi", "Mario",
    "Marth", "Mewtwo", "Ness", "Peach", "Pikachu", "Popo", "Jigglypuff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Young Link", "Dr. Mario",
    "Roy", "Pichu", "Ganondorf", "Nana"};

std::string sentence(std::string s) {
  if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32);
  return s.empty() || s.back() == '.' ? s : s + ".";
}

// The check against the disc's costume the file was made on; when its name doesn't say which, the first of the
// fighter's it passes against. `costume`: which that was.
check::Costume checked(const Card& card, const DatFile& file, const DiscFile& disc, int* costume) {
  check::Costume last;
  last.why = "the disc's own costume could not be read to compare with";
  const int n = costumes_of(card.subject);
  for (int k = -1; k < n; ++k) {
    const int c = k < 0 ? card.costume : k;
    if (c < 0 || c >= n || (k >= 0 && c == card.costume)) continue;
    const std::string name = costume_file(card.subject, c);
    std::vector<uint8_t> bytes;
    DatFile theirs;
    if (!disc || !(disc((name.substr(0, name.size() - 3) + "usd").c_str(), bytes) || disc(name.c_str(), bytes)) || !theirs.load(std::move(bytes))) continue;
    last = check::costume(file, theirs);
    *costume = c;
    if (last.wearable() || card.costume >= 0) break;   // its name said which: that one's verdict stands
  }
  return last;
}

Installed run(const Card& card, const DiscFile& disc, bool make) {
  Installed out;
  std::vector<uint8_t> bytes;
  if (!downloads::read(card.sha256, bytes)) { out.lines.push_back({Line::Bad, "The file is not on this PC."}); return out; }
  out.lines.push_back({Line::Good, "Size and fingerprint match the site."});
  if (card.kind == Kind::StageSkin) {
    // A stage's skin: the look of the disc's stage's parts, where the file's can stand in (file_check.h). The stage
    // itself stays the disc's, so there is nothing of it to put right.
    const int stage = stage_of(card.stage_file);
    const char* name = stage_file_of(stage);
    std::vector<uint8_t> theirs;
    if (!name) { out.lines.push_back({Line::Bad, "The site doesn't say which stage it is for."}); return out; }
    if (!disc || !disc(name, theirs)) { out.lines.push_back({Line::Bad, "The disc's own stage could not be read to compare with."}); return out; }
    const check::Stage c = check::stage(bytes, theirs, check::StageRules{stage, false}), with_others = check::stage(bytes, theirs, check::StageRules{stage, true});
    if (!c.opens) { out.lines.push_back({Line::Bad, sentence(c.why)}); out.lines.push_back({Line::Plain, "It can't be worn."}); return out; }
    out.lines.push_back({Line::Good, "The game can open it."});
    if (!c.taken) {
      out.lines.push_back({Line::Bad, "None of its parts has the stage's own joints."});
      out.lines.push_back({Line::Plain, "It can't be worn: it was built another way."});
      return out;
    }
    out.wearable = true;
    out.lines.push_back({c.taken == c.groups ? Line::Good : Line::Note, std::to_string(c.taken) + " of the stage's " + std::to_string(c.groups) + " parts take its look" + (c.taken == c.groups ? "." : "; the rest keep the disc's.")});
    if (with_others.taken == c.taken) out.lines.push_back({Line::Good, "Floor, walls and spawn points stay the disc's: fine online."});
    else out.lines.push_back({Line::Note, "Online, " + std::to_string(with_others.taken) + " do: the others stand elsewhere than the disc's."});
    for (const Skin& s : store::list(true, stage))
      if (s.source.sha256 == card.sha256) { out.worn = true; out.skin = s; break; }
    if (!out.worn && make) {
      Skin s;
      s.id = store::new_id();
      s.name = card.title.empty() ? card.file : card.title;
      if (s.name.size() > (size_t)kNameMax) s.name.resize((size_t)kNameMax);
      s.stage = true;
      s.subject = stage;
      s.source = {card.sha256, card.id, card.mod};
      if (!store::save(s) || !store::use(true, stage, 0, s.id)) { out.lines.push_back({Line::Bad, "The stage skin could not be saved."}); return out; }
      out.worn = true;
      out.skin = s;
    }
    if (out.worn) out.lines.push_back({Line::Plain, store::in_use(true, stage, 0) == out.skin.id ? "It is this stage's look now." : "Kept as one of this stage's skins."});
    return out;
  }
  if (card.kind != Kind::Costume) {
    out.lines.push_back({Line::Note, "Kept on this PC."});
    out.lines.push_back({Line::Plain, "Effects can't be worn yet in this version."});
    return out;
  }
  const std::string who = fighter_name(card.subject);
  DatFile file;
  if (who.empty() || !file.load(std::move(bytes))) { out.lines.push_back({Line::Bad, who.empty() ? "Its name doesn't say whose costume it is." : "It is not a file the game can open."}); return out; }
  int costume = 0;
  const check::Costume c = checked(card, file, disc, &costume);
  if (!c.opens) { out.lines.push_back({Line::Bad, sentence(c.why)}); out.lines.push_back({Line::Plain, "It can't be worn."}); return out; }
  out.lines.push_back({Line::Good, "The game can open it."});
  if (!c.same_tree) {
    out.lines.push_back({Line::Bad, "Its skeleton hasn't " + who + "'s joints."});
    out.lines.push_back({Line::Plain, "It can't be worn: the moves are made for " + who + "'s."});
    return out;
  }
  out.wearable = true;
  if (c.moved) {
    out.lines.push_back({Line::Note, std::to_string(c.moved) + (c.moved == 1 ? " joint is" : " joints are") + " placed differently."});
    out.lines.push_back({Line::Plain, "Online it plays with " + who + "'s own skeleton."});
  } else out.lines.push_back({Line::Good, who + "'s own skeleton: fine online."});
  // The costume made on it, if there is one already.
  for (const Skin& s : store::list(false, card.subject))
    if (s.source.sha256 == card.sha256) { out.worn = true; out.skin = s; break; }
  if (!out.worn && make) {
    Skin s;
    s.id = store::new_id();
    s.name = card.title.empty() ? card.file : card.title;
    if (s.name.size() > (size_t)kNameMax) s.name.resize((size_t)kNameMax);
    s.subject = card.subject;
    s.costume = costume;
    s.slot = store::free_slot(card.subject);
    s.source = {card.sha256, card.id, card.mod};
    if (!s.slot) { out.lines.push_back({Line::Note, "All of " + who + "'s added costumes are taken: remove one first."}); return out; }
    if (!store::save(s) || !store::use(false, s.subject, store::place_of(s), s.id)) { out.lines.push_back({Line::Bad, "The costume could not be saved."}); return out; }
    out.worn = true;
    out.skin = s;
  }
  if (out.worn) out.lines.push_back({Line::Plain, "Now " + who + "'s costume " + std::to_string(costumes_of(card.subject) + out.skin.slot) + "."});
  return out;
}

}  // namespace

const char* fighter_name(int subject) { return subject >= 0 && subject < 27 ? kFighters[subject] : ""; }
Installed look(const Card& card, const DiscFile& disc) { return run(card, disc, false); }
Installed install(const Card& card, const DiscFile& disc) { return run(card, disc, true); }

}  // namespace cosmetics::nucleus
