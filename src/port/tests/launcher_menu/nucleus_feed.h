// The offline menu check's stand-in for SSBM Nucleus (NUCLEUS=<folder>): the network worker is started with answers
// made here, shaped as the site's, so Cosmetics > SSBM Nucleus can be opened and seen with nothing leaving the PC.
// The folder holds what a picture and a download bring: portrait.png (any PNG) and costume.dat (a costume file for
// Fox's green), thumb.webp (any WebP); without them the cards have no picture and the download brings a file that is not the card's.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "downloads.h"
#include "nucleus_net.h"

inline void nucleus_feed(const std::string& folder, const std::string& keep, cosmetics::nucleus::DiscFile disc) {
  using namespace cosmetics;
  static std::vector<uint8_t> portrait, costume, thumb;
  auto read = [](const std::string& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}); };
  portrait = read(folder + "/portrait.png");
  costume = read(folder + "/costume.dat");
  thumb = read(folder + "/thumb.webp");   // a stage skin's or an effect's small picture
  downloads::open(keep);
  static const std::string sha = downloads::sha256_of(costume);
  nucleus::net::start([](const std::string& url, const std::vector<std::string>&, size_t) {
    nucleus::net::Reply r;
    r.status = 200;
    auto has = [&](const char* s) { return url.find(s) != std::string::npos; };
    auto card = [&](int id, const char* type, const std::string& title, const std::string& file, const std::string& character, const std::string& stage_file, bool real) {
      static const char* const kMakers[4] = {"craiglundblom", "ethanh02", "Gay Lord Erika", "Vancity_Primal"};
      std::string hash(64, "0123456789abcdef"[id % 16]);
      return "{\"id\":" + std::to_string(id) + ",\"mod_id\":" + std::to_string(9000 + id / 4) + ",\"mod_card_count\":" + std::to_string(1 + id % 4) + ",\"type\":\"" + type + "\",\"title\":\"" + title +
             "\",\"creator\":\"" + kMakers[id % 4] + "\",\"author\":\"SSBM Textures\",\"filename\":\"Pack/" + file + "\",\"character\":\"" + character + "\",\"color\":\"Green\",\"stage_file\":" +
             (stage_file.empty() ? "null" : "\"" + stage_file + "\"") + ",\"slippi_safe\":null,\"download_count\":" + std::to_string(2000 - id * 7) +
             ",\"page_url\":\"https://ssbmnucleus.net/post/" + std::to_string(id) + "/a-mod\",\"csp_url\":" + (std::string(type) == "costume" ? "\"https://media.ssbmnucleus.net/p/" + std::to_string(id) + ".png\"" : "null") +
             ",\"thumbnail_url\":\"https://media.ssbmnucleus.net/t/" + std::to_string(id) + "__thumb.webp\",\"portrait_shared\":" + (id % 5 == 0 ? "true" : "false") + ",\"download_url\":\"https://ssbmnucleus.net/api/public/v1/mods/1/download?file=" + std::to_string(id) +
             "\",\"size\":" + std::to_string(real ? costume.size() : 400000 + (size_t)id * 1000) + ",\"sha256\":\"" + (real ? sha : hash) + "\"}";
    };
    static const char* const kTitles[6] = {"Monochrome Animelee", "Agent Spacies", "Shadow over Fox", "DBZ Pack | Goku", "TF2 Scout Fox", "A very long name for a costume pack"};
    if (has("/cards/counts")) {
      r.body = has("type=effects") ? "{\"data\":{\"Fox\":32,\"Falco\":151,\"Mario\":15,\"Marth\":15},\"total\":268}"
                                   : "{\"data\":{\"Fox\":680,\"Falco\":650,\"Captain Falcon\":548,\"Marth\":520,\"Luigi\":227,\"Peach\":209,\"Mario\":300,\"Ice Climbers\":90,\"Mr. Game And Watch\":12},\"total\":5594}";
    } else if (has("/cards?")) {
      const bool second = has("cursor=");
      std::string list;
      if (has("type=stage_skin")) {
        static const char* const kFiles[6] = {"GrNLa.dat", "GrNBa.dat", "GrOp.dat", "GrNLa.dat", "GrSt.dat", "GrNLa.dat"};
        for (int i = 0; i < 6 && !second; ++i) list += std::string(i ? "," : "") + card(500 + i, "stage_skin", std::string("Stage skin ") + std::to_string(i + 1), std::string("Gr-skin-") + std::to_string(i) + ".dat", "", kFiles[i], false);
        r.body = "{\"data\":[" + list + "],\"next_cursor\":null,\"total\":6}";
      } else if (has("type=effects")) {
        for (int i = 0; i < 5 && !second; ++i) list += std::string(i ? "," : "") + card(700 + i, "effects", std::string("Laser ") + std::to_string(i + 1), i % 2 ? "EfFxData.dat" : "PlFx rainbow laser.dat", "Fox", "", false);
        r.body = "{\"data\":[" + list + "],\"next_cursor\":null,\"total\":5}";
      } else {
        const int from = second ? 100 : 0;
        for (int i = 0; i < (second ? 9 : 20); ++i) list += std::string(i ? "," : "") + card(from + i + 1, "costume", kTitles[(from + i) % 6], "PlFxGr.dat", "Fox", "", from + i == 0);
        r.body = "{\"data\":[" + list + "],\"next_cursor\":" + (second ? "null" : "\"QDI\"") + ",\"total\":29}";
      }
    } else if (has("/download?file=")) r.body.assign(costume.begin(), costume.end());
    else if (has("__thumb.webp") && !thumb.empty()) r.body.assign(thumb.begin(), thumb.end());
    else if (has("media.ssbmnucleus.net") && !portrait.empty()) r.body.assign(portrait.begin(), portrait.end());
    else r.status = 404;
    return r;
  }, nucleus::user_agent("check", ""), std::move(disc));
}
