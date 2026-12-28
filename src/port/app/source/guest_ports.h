// Guests coming in on the lobby room's character select (docs/lobby-ports-2026-12-23.md): START on a controller nobody
// plays with asks which port on the signs themselves. Looking at a port keeps nobody off it: the first A or START takes
// it, and the others move on. With no port free the guest gets in the room's line; START there shows their place, B
// and unplugging leave it. Pure, stepped once a frame by source_host.cpp; the select (mu_room_ports.inc) draws the
// signs and the boxes. tests/yougame_online/guest_ports_test.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

namespace source_port {

struct GuestPorts {
  enum : uint16_t { kLeft = 0x0001, kRight = 0x0002, kA = 0x0100, kB = 0x0200, kStart = 0x1000 };
  static constexpr int kGuests = 3, kGroup = 4;

  // The room and this PC's controllers, as they are now.
  struct Sees {
    bool on = false;                 // the room's select is up and nothing of ours is over it
    bool plugged[4] = {};
    uint16_t held[4] = {};           // kLeft..kStart (the stick counts as the D-pad)
    int main = -1;                   // this PC's player's controller
    int guest[4] = {};               // the guest number (2-4) a controller plays as, 0 none
    int port[4] = {-1, -1, -1, -1};  // that guest's port
    int line[4] = {};                // their place in the room's line, 0 not in it
    bool free[4] = {};               // a port anybody can take
    int waiting = 0;                 // players in the room's line: the free ports are theirs first
    int members = 1;                 // this player's group
    std::string name[4];             // each controller's last profile's name, empty: none (then "Guest n")
  };
  struct Act {
    enum Kind { Add, Remove, Full, Choose, Move, Back } kind = Add;   // the last three: sounds only
    int controller = 0, port = -1;
    std::string name;
  };
  struct Said { std::string a, b; bool long_ = false; };   // a notice: its two lines; twice as long to read

  int looks[4] = {-1, -1, -1, -1};     // controller k's box: the port it is on, -1 none
  std::string name[4];
  int spare = 0;                       // controllers plugged in that nobody plays with
  std::deque<Said> said;

  // A controller that was just given a port keeps its buttons to itself until it has let go of them: the START that
  // took the port isn't a START on it.
  bool quiet(int controller) const { return controller >= 0 && controller < 4 && quiet_[controller]; }

  std::vector<Act> step(const Sees& s) {
    std::vector<Act> out;
    uint16_t press[4];
    for (int k = 0; k < 4; ++k) {
      press[k] = s.plugged[k] ? (uint16_t)(s.held[k] & ~last_[k]) : 0;
      last_[k] = s.plugged[k] ? s.held[k] : 0xFFFF;
      if (quiet_[k] && (!s.plugged[k] || !(s.held[k] & (kA | kB | kStart)))) quiet_[k] = false;
    }
    if (!s.on) {
      for (int k = 0; k < 4; ++k) { looks[k] = -1; adding_[k] = 0; place_[k] = s.line[k]; port_[k] = s.port[k]; }
      spare = 0;
      return out;
    }
    news(s, out);
    bool open[4];   // free, and nobody of ours on their way to it
    int n_free = 0;
    for (int p = 0; p < 4; ++p) {
      open[p] = s.free[p];
      for (int k = 0; k < 4; ++k) if (adding_[k] > 0 && want_[k] == p) open[p] = false;
      n_free += open[p];
    }
    const auto next = [&](int from, int by) {
      for (int i = 1; i <= 4; ++i) { const int p = ((from + by * i) % 4 + 4) % 4; if (open[p]) return p; }
      return -1;
    };
    spare = 0;
    for (int k = 0; k < 4; ++k) {
      if (adding_[k] > 0) {   // asked for; seated within moments, or the lobby said no
        if (s.guest[k] && (s.port[k] >= 0 || s.line[k] > 0)) adding_[k] = 0;
        else if (--adding_[k] == 0 && s.guest[k]) out.push_back({Act::Remove, k, -1, name[k]});
        continue;
      }
      if (!s.plugged[k] || k == s.main || s.guest[k]) { looks[k] = -1; continue; }
      ++spare;
      if (looks[k] >= 0 && !open[looks[k]]) {   // somebody was first
        looks[k] = next(looks[k], 1);
        if (looks[k] < 0) { take(s, k, -1, out); continue; }
      }
      if (looks[k] < 0) {
        if (!(press[k] & kStart)) continue;
        int coming = 0;
        for (int o = 0; o < 4; ++o) coming += adding_[o] > 0 && !s.guest[o];
        if (s.members + coming >= kGroup) {
          out.push_back({Act::Full, k, -1, ""});
          tell(k, "Your group is full", "Four players at most");
          continue;
        }
        name[k] = named(s, k);
        const int p = n_free > s.waiting ? next(-1, 1) : -1;
        if (p < 0) { take(s, k, -1, out); continue; }
        looks[k] = p;
        out.push_back({Act::Choose, k, p, name[k]});
      } else if (press[k] & kB) {
        looks[k] = -1;
        out.push_back({Act::Back, k, -1, name[k]});
      } else if (press[k] & (kA | kStart)) {
        const int p = looks[k];
        take(s, k, p, out);
        open[p] = false;
        --n_free;
      } else if (press[k] & (kLeft | kRight)) {
        const int p = next(looks[k], press[k] & kRight ? 1 : -1);
        if (p >= 0 && p != looks[k]) { looks[k] = p; out.push_back({Act::Move, k, p, name[k]}); }
      }
    }
    // Guests in the line: START says their place again, B leaves it, and so does the controller coming out.
    for (int k = 0; k < 4; ++k) {
      if (!s.guest[k] || s.port[k] >= 0 || !s.line[k] || adding_[k] > 0) continue;
      if (!s.plugged[k] ? ++out_[k] >= 30 : (press[k] & kB) != 0) {   // (half a second: a loose plug)
        out.push_back({Act::Remove, k, -1, name[k]});
        tell(k, name[k] + " left the queue", "");
        gone_[k] = 60;
      } else if (press[k] & kStart) say_place(k, s.line[k]);
      if (s.plugged[k]) out_[k] = 0;
    }
    return out;
  }

 private:
  uint16_t last_[4] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
  bool quiet_[4] = {};
  int adding_[4] = {}, want_[4] = {-1, -1, -1, -1};
  int place_[4] = {}, port_[4] = {-1, -1, -1, -1}, out_[4] = {}, gone_[4] = {};
  struct From { int k; };
  std::deque<From> from_;

  static std::string nth(int n) { char b[16]; std::snprintf(b, sizeof b, "%d%s", n, n % 10 == 1 && n % 100 != 11 ? "st" : n % 10 == 2 && n % 100 != 12 ? "nd" : n % 10 == 3 && n % 100 != 13 ? "rd" : "th"); return b; }
  std::string named(const Sees& s, int k) const {
    if (!s.name[k].empty()) return s.name[k];
    for (int n = 1;; ++n) {   // the first Guest n nobody here goes by
      const std::string g = "Guest " + std::to_string(n);
      bool used = false;
      for (int o = 0; o < 4; ++o) used |= o != k && name[o] == g && (s.guest[o] || looks[o] >= 0 || adding_[o] > 0);
      if (!used) return g;
    }
  }
  void tell(int k, const std::string& a, const std::string& b) {   // a newer word of the same guest replaces one still waiting
    for (size_t i = 1; i < said.size(); ++i) if (from_[i].k == k) { said.erase(said.begin() + (long)i); from_.erase(from_.begin() + (long)i); break; }
    said.push_back({a, b});
    from_.push_back({k});
  }
  void say_place(int k, int place) { tell(k, name[k] + " added to the queue", nth(place) + " in line"); }
  void take(const Sees&, int k, int port, std::vector<Act>& out) {
    looks[k] = -1;
    adding_[k] = 180;
    want_[k] = port;
    quiet_[k] = true;
    place_[k] = 0;
    port_[k] = -1;
    out.push_back({Act::Add, k, port, name[k]});
  }
  void news(const Sees& s, std::vector<Act>&) {
    for (int k = 0; k < 4; ++k) {
      if (gone_[k] > 0) { --gone_[k]; continue; }
      if (s.guest[k]) {
        if (name[k].empty()) name[k] = named(s, k);
        if (s.line[k] && s.port[k] < 0 && !place_[k] && port_[k] < 0) say_place(k, s.line[k]);
        if (s.port[k] >= 0 && place_[k]) { tell(k, name[k] + " is in", "Port " + std::to_string(s.port[k] + 1)); quiet_[k] = true; }
      }
      place_[k] = s.port[k] >= 0 ? 0 : s.line[k];
      port_[k] = s.port[k];
    }
  }

 public:
  void notify(const std::string& a, const std::string& b) { said.push_back({a, b, true}); from_.push_back({-1}); }   // not a guest's
  void shown() { if (!said.empty()) { said.pop_front(); from_.pop_front(); } }   // the first notice has been read
};

// The notice's time on the screen: it opens over 10 frames, stays 150 (60 with another waiting) and shuts over 10.
struct QueueNotice {
  static constexpr int kIn = 10, kStay = 150, kSoon = 60, kOut = 10;
  int t = 0, stay = kStay;
  int open() const { return t < kIn ? t : t >= kIn + stay ? kIn + stay + kOut - t : kIn; }   // 0-10
  bool step(bool waits, bool twice = false) {   // true: it is over
    if (t == 0) stay = twice ? 2 * kStay : kStay;
    ++t;
    if (waits && !twice && t > kSoon && t < kIn + stay) t = kIn + stay;
    if (t < kIn + stay + kOut) return false;
    t = 0;
    return true;
  }
};

// Invitations to this PC's player, told on the select as they come (the user, 2026-12-25: nothing said so there). They
// are answered on the lobby's page (BACK on the select). Each is told once while it stands, also the ones that came meanwhile.
struct InviteNews {
  struct One { std::string from, name, into; bool operator==(const One& o) const { return from == o.from && into == o.into; } };   // into: the room or event; empty: their group
  std::vector<One> told;
  std::vector<GuestPorts::Said> step(const std::vector<One>& now) {
    std::vector<GuestPorts::Said> out;
    for (const One& i : now)
      if (std::find(told.begin(), told.end(), i) == told.end())
        out.push_back({i.name + " invites you to " + (i.into.empty() ? "their group" : i.into), "Answer on the lobby's page", true});
    told = now;
    return out;
  }
};

}  // namespace source_port
