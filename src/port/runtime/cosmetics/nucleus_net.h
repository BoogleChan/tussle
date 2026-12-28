// Cosmetics, module nucleus_net: SSBM Nucleus over the network, off the menu's thread (nucleus.h has the addresses and
// the answers' reading; this asks for them). One worker does one request at a time, so the site is never asked twice
// at once. The menu calls what is here every frame: each call answers at once with what is known and, where nothing
// is, starts the request.
//
// The site's rules kept here: its User-Agent on every request; a list not asked again within ten minutes (what was
// read stays in memory for the run); a file fetched once, through its counted address, and kept (downloads.h).
// The network itself is given (`Transport`): the program's is runtime/online/yg_http's, a test's is its own.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "nucleus.h"
#include "nucleus_install.h"

namespace cosmetics::nucleus::net {

struct Reply { int status = 0; std::string body, error; };
// A GET of one of the site's own addresses; `most`: bytes it may answer with. Blocking; called on the worker.
using Transport = std::function<Reply(const std::string& url, const std::vector<std::string>& headers, size_t most)>;

void start(Transport transport, const std::string& user_agent, DiscFile disc);
void stop();                          // waits for the request in flight

enum class State { None, Waiting, Ready, Failed };

// ---- lists
struct Cards {
  State state = State::None;          // Failed: nothing could be read (`error`); with cards, the last page could not
  std::vector<Card> cards;            // every page read so far, in the site's order
  int total = 0;
  bool more = false;                  // the site has further pages
  std::string error;
};
// What is known of the request (`cursor` and `limit` are this module's), read up to `want` cards: asks for the first
// page, and for further ones while fewer than `want` are here and the site has more.
Cards cards(const Ask& ask, size_t want);
void again(const Ask& ask);           // a failed one, tried once more
struct Counts { State state = State::None; std::map<int, int> by_subject; int total = 0; };
Counts counts(Kind kind);

// ---- pictures: the bytes of one of the site's pictures (a PNG or WebP file), fetched once a run. Null: not here yet.
std::shared_ptr<const std::vector<uint8_t>> picture(const std::string& url);

// ---- a download
struct Download {
  State state = State::None;          // Ready: it arrived and was checked (`result`); Failed: `error`
  Installed result;
  std::string error;
};
void download(const Card& card);      // through its counted address, kept (downloads.h), then installed
Download download_of(const std::string& sha256);
void forget(const std::string& sha256);   // its outcome, once shown or when the file is removed

// Another player's skin is made on a file of the site's that is not on this PC: it is fetched by its ids as one that
// is only shown (the site's `view=1`: not counted), and kept only if its SHA-256 is the one the skin names. Nothing
// is installed: the file is theirs to wear. Asked once a run for each file.
void want(const Skin& skin);

void wait_idle();                     // tests: until the worker has nothing left

}  // namespace cosmetics::nucleus::net
