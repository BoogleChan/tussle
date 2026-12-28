// Cosmetics, module nucleus: SSBM Nucleus's public catalog (https://ssbmnucleus.net/developers, read 2026-12-27), as
// far as Cosmetics uses it: its cards for costumes and stage skins (docs/nucleus-downloads-2026-12-27.md).
//
// This file only makes the requests' addresses and reads the answers; nothing here touches the network or a file, so
// it is tested offline. What the site says is another party's text: every string is cut to size and to the letters our
// font has, every address must be the site's own (https, ssbmnucleus.net or media.ssbmnucleus.net), a size and a
// SHA-256 must be there before a card can be downloaded.
//
// What the site asks of a tool (its "Etiquette"): a User-Agent that names the tool and a contact; lists asked no more
// than once in 10 minutes (its answers are cached that long); a download through `download_url`, so the creator gets
// the count; the creator shown, with the mod's page; what was downloaded kept, not fetched again.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace cosmetics::nucleus {

constexpr const char* kBase = "https://ssbmnucleus.net/api/public/v1";
constexpr int kPageMost = 100;                  // the site's most cards in one answer
constexpr int64_t kFileMost = 8 * 1024 * 1024;  // bytes: the disc's largest costume is under 1 MB, its largest stage under 4
constexpr int kListSeconds = 600;               // a list is asked again no sooner

// Effects: a fighter's effects with another look. On the site most are the fighter's own data file (Pl<xx>.dat), which
// also holds its moves and numbers, and some its effect file (Ef<xx>Data.dat).
enum class Kind { Costume, StageSkin, Effects };
const char* type_name(Kind k);                          // the site's word: "costume", "stage_skin", "effects"

struct Card {
  int64_t id = 0, mod = 0;            // the file's and its mod's: stable, and what a room names it by, with `sha256`
  Kind kind = Kind::Costume;
  std::string title, creator, author; // `creator` is who made it (shown); `author` the account that uploaded it
  std::string file;                   // its name, without the pack's folders: "PlFxGr.dat"
  std::string character, color;       // as the site writes them
  std::string stage_file;             // a stage skin's: the disc file it stands in for, "GrNLa.dat"; empty: the site doesn't know
  int subject = -1, costume = -1;     // a costume's, from its file's name (skin.h's ids); -1: not one of the disc's names.
                                      // An effect's: `subject` from its file's name, else from `character`; no costume
  int slippi_safe = -1;               // the site's own hint: 1 yes, 0 no, -1 unknown. Ours is the check on this PC
  int64_t size = 0;
  std::string sha256;                 // 64 lowercase hex digits
  int downloads = 0;
  int pack = 1;                       // how many cards its mod has (a pack of several)
  bool shared_portrait = false;       // its portrait may be another file's of the pack: tell them apart by `file`
  std::string page, portrait, stock, preview, thumb;   // addresses; any may be empty
  std::string download;               // counted, and redirects to the file
  // It can be fetched and checked: a file of its own on the site, with its size and hash.
  bool ready() const { return !download.empty() && size > 0 && size <= kFileMost && sha256.size() == 64; }
};

struct Page {
  std::vector<Card> cards;
  std::string next;                   // the cursor for the next page; empty: the last
  int total = 0;                      // every card the request matches
};

// ---- requests
struct Ask {
  Kind kind = Kind::Costume;
  int subject = -1;                   // a costume's or an effect's fighter (skin.h's id); -1: every fighter's
  std::string words;                  // a search in titles and creators; empty: none
  bool newest = false;                // else the most downloaded first
  int mod = 0;                        // only this mod's (a pack)
  std::string cursor;
  int limit = 50;
};
std::string cards_url(const Ask& a);
std::string counts_url(Kind kind);
// A card's download as one that isn't counted: for a file only shown, such as another player's costume (the site's
// own example). Empty when `download` isn't the site's.
std::string view_url(const std::string& download);
// The User-Agent the site asks for: the program's name and version, and where to reach its makers.
std::string user_agent(const std::string& version, const std::string& contact);

// ---- answers
// False with `error` (the site's own words where it gave any) when the text isn't an answer of that kind.
bool read_cards(const std::string& json, Page& out, std::string* error = nullptr);
// How many cards of a kind each fighter has, by skin.h's id (Popo's and Nana's together under 14).
bool read_counts(const std::string& json, std::map<int, int>& by_subject, int* total = nullptr, std::string* error = nullptr);

// ---- names
const char* slug(int subject);                           // "captain-falcon"; null: no such fighter on the site
int subject_named(const std::string& character);         // under any of the site's spellings; -1
// One of the site's own addresses: https, on ssbmnucleus.net or media.ssbmnucleus.net, nothing odd in it.
bool own_address(const std::string& url);
// A stage skin's place: Slippi's stage id for a disc file ("GrNLa.dat": 32), -1 for one that isn't a versus stage.
int stage_of(const std::string& stage_file);
const char* stage_file_of(int stage);                    // and back; null

}  // namespace cosmetics::nucleus
