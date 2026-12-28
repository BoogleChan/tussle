// YouGame online, module yg_listing: does YouGame list the release our tickets report, and what is its record
// of that release (the ticket's native_build)? Read from the game's public page, yougame.co/g/melee-unlocked,
// as melee-unlocked 1.0.95 does: the page carries {"buildId","version","platform"} records, escaped in a script.
// A release YouGame doesn't list has no record; its tickets name none and meet launcher players only.
// Reference: melee-unlocked 1.0.95 port/app/launcher_yougame.cpp listed_builds, native_build_from_listing.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

namespace online::yg::listing {

struct Record { std::string id, version, platform; };
// Every build record on the page (pure: no network).
std::vector<Record> records(const std::string& page);
// YouGame's record of `version` for `platform` ("windows", "linux"), or "" (pure).
std::string native_build(const std::string& page, const std::string& version, const char* platform);

// The release YouGame lists now (pure): the highest "x.y.z" among the records and the page's own
// "version":"vx.y.z". YouGame keeps only melee-unlocked's newest release listed, and it changes often, so
// our tickets report this one (compat::kProtocolRelease when the page can't be read). Our room key keeps
// our own protocol revision: if melee-unlocked bumps it, its players sit in another pool and we stop
// meeting them instead of desyncing.
std::string current_release(const std::string& page);
// a newer than b, comparing dotted numbers ("1.0.10" > "1.0.9").
bool newer(const std::string& a, const std::string& b);

struct Result {
  bool read = false;         // the page was read
  std::string release;       // the release YouGame lists now ("" when the page names none)
  std::string native_build;  // YouGame's record of it for this platform ("" when none)
  std::string error;
};
// Blocking: one request. Cached for a minute.
Result fetch();

}  // namespace online::yg::listing
