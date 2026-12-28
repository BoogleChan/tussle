// YouGame online, module yg_compat: the room key. YouGame's rooms only pair players whose keys are equal, so
// this decides who can meet whom. It must stay byte-identical to melee-unlocked's for the modes we share with
// its players (Unranked, Direct, Ranked); tests/yougame_online compares it with 1.0.95's own header.
//
//   "mu-<pool>-p<protocol>" + "-st" (Static Recomp; not in Direct) + "-r<digest 8>" (Ranked) + "-<tag>"
//
// <pool> is "any" (every Melee Unlocked release meets every other; owner 11-19 in 1.0.95). <protocol> is
// melee-unlocked's online protocol revision: bumped when two builds can't finish a session together.
// <tag> is empty for the shared modes. Our own modes pass a tag of ours, so YouGame only pairs our players
// for them (the user, 2026-12-18).
// Reference: melee-unlocked 1.0.95 port/runtime/hle/yougame_compatibility.h, yougame_link.cpp compatibility().
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cctype>
#include <string>

namespace online::yg::compat {

// The online protocol revision of the melee-unlocked release our netplay matches (1.0.95: 2).
inline constexpr int kOnlineProtocol = 2;
// The melee-unlocked release whose protocol and messages ours were checked against. Tickets report the
// release YouGame lists now (yg_listing::current_release); this one only when the listing can't be read.
// 1.0.96 (2026-12-17) has the same room key, protocol revision and netplay code as 1.0.95.
inline constexpr const char* kProtocolRelease = "1.0.96";

enum class Mode { Ranked = 0, Unranked = 1, Direct = 2 };

// A digest is 64 lowercase hex characters (a ranked rules digest).
inline bool hex64(const std::string& s) {
  if (s.size() != 64) return false;
  for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  return true;
}

// The key for one search. static_engine: this game runs the Static Recomp. rules_digest: Ranked's rules
// (empty elsewhere). tag: empty for melee-unlocked's shared modes. Empty result: a malformed digest.
inline std::string key(Mode mode, bool static_engine, const std::string& rules_digest = {}, const std::string& tag = {},
                       const std::string& pool = "any") {
  if (!rules_digest.empty() && !hex64(rules_digest)) return {};
  std::string base = "mu-" + pool + "-p" + std::to_string(kOnlineProtocol);
  for (char& c : base) if (!std::isalnum((unsigned char)c) && c != '.' && c != '-') c = '-';
  // Direct plays across engines (1.0.95: a hidden pair run, 0 of 2,800 checksums apart); the rest keep their own.
  const bool engine = static_engine && mode != Mode::Direct;
  std::string suffix = engine ? "-st" : "";
  if (!rules_digest.empty()) suffix += "-r" + rules_digest.substr(0, 8);
  if (!tag.empty()) suffix += "-" + tag;
  std::string result = base.substr(0, 64 - suffix.size()) + suffix;
  // A version ending in "-st" at the cut would read as a Static key: shorten the Static one once more.
  if (engine && result == key(Mode::Direct, false, rules_digest, tag, pool)) result = base.substr(0, 63 - suffix.size()) + suffix;
  return result;
}

}  // namespace online::yg::compat
