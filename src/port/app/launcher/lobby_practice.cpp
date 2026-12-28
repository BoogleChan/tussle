// Solo practice while waiting in a lobby (lobby_practice.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_practice.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <utility>
#include <nlohmann/json.hpp>

namespace launcher::practice {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {
enum { Falcon = 0, Dk = 1, Fox = 2, Bowser = 5, Link = 6, Luigi = 7, Mario = 8, Marth = 9, Mewtwo = 10, Ness = 11,
       Peach = 12, Pikachu = 13, Icies = 14, Samus = 16, Yoshi = 17, Zelda = 18, Sheik = 19, Falco = 20, Doc = 22, Ganon = 25 };
constexpr uint32_t bits(std::initializer_list<int> list) {
  uint32_t b = 0;
  for (int c : list) b |= 1u << c;
  return b;
}
constexpr uint32_t kSpacies = bits({Fox, Falco});
const Event kTable[kEvents] = {
    {1, "Training Lab", kPickOpponent, true, 0, 0, "Free practice with complete control."},
    {1, "L-Cancel Training", kNoOpponent, true, 0, 0, "Practice L-Cancelling on a stationary CPU."},
    {1, "Ledgedash Training", kNoOpponent, true, 0, 0, "Practice Ledgedashes!"},
    {1, "Wavedash Training", kNoOpponent, true, 0, 0, "Practice timing your wavedash."},
    {1, "Techchase Training", kPickOpponent, true, 0, 0, "Practice chasing techs! A useful tool to extend combos."},
    {1, "Combo Training", kPickOpponent, true, 0, 0, "L + D-pad adjusts percent. D-pad down moves the CPU."},
    {1, "Attack on Shield", kPickOpponent, false, 0, 0, "Practice attacks on a shielding opponent."},
    {1, "Reversal Training", kPickOpponent, true, 0, 0, "Practice out of shield punishes!"},
    {1, "SDI Training", Fox, false, 0, 0, "Use Smash DI to escape Fox's up-air!"},
    {1, "Powershield Training", Falco, false, 0, 0, "Powershield Falco's laser!"},
    {1, "Ledgetech Training", Falco, true, 0, 0, "Practice ledgeteching Falco's down-smash!"},
    {1, "Amsah-Tech Training", Marth, true, 0, 0, "Taunt to have Marth Up-B, then ASDI down and tech!"},
    {1, "Shield Drop Training", kPickOpponent, true, 0, 0, "Counter with a shield-drop aerial!"},
    {1, "Waveshine SDI", Fox, false,
     bits({Doc, Mario, Bowser, Peach, Yoshi, Dk, Falcon, Ganon, Ness, Samus, Zelda, Link}), 0,
     "Use Smash DI to get out of Fox's waveshine!"},
    {1, "Slide-Off Training", Marth, false, 0, 0, "Use Slide-Off DI to slide off the platform and counter attack!"},
    {1, "Grab Mash Training", Marth, false, 0, 0, "Mash buttons to escape the grab as quickly as possible!"},
    {2, "Ledgetech Marth Counter", Marth, true, kSpacies, 0, "Practice ledgeteching Marth's counter!"},
    {2, "Edgeguard Training", kPickOpponent, true, 0, bits({Fox, Falco, Zelda, Falcon, Marth}),
     "Finish off the enemy after you hit them offstage!"},
    {2, "Side-B Sweetspot", Marth, true, kSpacies, 0, "Use a sweetspot Side-B to avoid Marth's down-tilt."},
    {2, "Laser Land Training", kNoOpponent, true, kSpacies, 0, "Use a laser to board platforms instantly!"},
    {2, "Escape Sheik Techchase", Sheik, false, bits({Yoshi, Falcon, Falco, Fox, Pikachu}), 0,
     "Escape the tech chase with a shine or jab SDI!"},
    {2, "Escape DThrow Knee", Falcon, false, bits({Peach, Mario, Doc, Luigi, Mewtwo, Zelda, Icies, Marth}), 0,
     "Airdodge out of Falcon's down throw knee!"},
    {2, "Float Cancel Training", kNoOpponent, false, bits({Peach}), 0, "Practice Peach's most important technique!"},
    {0, "Eggs-ercise", kNoOpponent, true, 0, 0, "Break the eggs! Only strong hits will break them."},
    {0, "Slalom", kNoOpponent, false, 0, 0, "Dash-dance around poles as quickly as you can!"},
    {0, "Shined Blind", kNoOpponent, false, kSpacies, 0, "How many shines can you perform in 10 seconds?"},
    {0, "Reaction Test", Fox, false, 0, 0, "Press any button when you see or hear Fox shine!"},
    {0, "Under Fire", kNoOpponent, false, 0, 0, "Ledgestall to remain invincible while the lava rises!"},
};
bool allowed(uint32_t mask, int character) {
  return !mask || (character >= 0 && character < 26 && (mask >> (character == Sheik ? Zelda : character) & 1));
}
Fighter fighter_from(const json& j) {
  Fighter f;
  if (!j.is_object()) return f;
  if (const auto c = j.find("char"); c != j.end() && c->is_number_integer()) {
    const long long v = c->get<long long>();
    if (v >= 0 && v < 26) f.character = (int)v;
  }
  if (const auto c = j.find("costume"); c != j.end() && c->is_number_integer() && f.character >= 0) {
    const long long v = c->get<long long>();
    if (v >= 0 && v < 6) f.costume = (int)v;
  }
  if (const auto n = j.find("name"); n != j.end() && n->is_string()) f.name = n->get<std::string>().substr(0, 24);
  return f;
}
}  // namespace

const Event& event(int index) { return kTable[std::clamp(index, 0, kEvents - 1)]; }
int event_place(int index) {
  int place = 0;
  for (int i = 0; i < index && i < kEvents; ++i) place += kTable[i].page == event(index).page;
  return place;
}
int event_index(const std::string& name) {
  for (int i = 0; i < kEvents; ++i) if (name == kTable[i].name) return i;
  return -1;
}
int event_at(int page, int place) {
  for (int i = 0; i < kEvents; ++i) if (kTable[i].page == page && place-- == 0) return i;
  return -1;
}

std::string to_json(const Settings& s) {
  auto fighter = [](const Fighter& f) {
    json j = {{"char", f.character}, {"costume", f.costume}};
    if (!f.name.empty()) j["name"] = f.name;
    return j;
  };
  // By name: the events may move in a later TM-CE. A name cut inside a letter must not throw: replaced.
  return json{{"version", 1}, {"buttons", s.buttons}, {"event", s.event < 0 ? "" : event(s.event).name},
              {"opponent", (int)s.opponent}, {"set", fighter(s.set)}, {"last", fighter(s.last)}}
      .dump(1, ' ', false, json::error_handler_t::replace);
}
Settings from_json(const std::string& text) {
  Settings s;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return s;
  if (const auto b = j.find("buttons"); b != j.end() && b->is_number_integer()) {
    const long long v = b->get<long long>();
    if (v > 0 && v <= 0xFFFF && buttons_ok((uint16_t)v)) s.buttons = (uint16_t)v;
  }
  if (const auto e = j.find("event"); e != j.end() && e->is_string()) {
    const std::string name = e->get<std::string>();
    if (name.empty()) s.event = kEventList;
    else if (const int i = event_index(name); i >= 0) s.event = i;
  }
  if (const auto o = j.find("opponent"); o != j.end() && o->is_number_integer()) {
    const long long v = o->get<long long>();
    if (v >= 0 && v <= 2) s.opponent = (Opponent)v;
  }
  if (const auto f = j.find("set"); f != j.end())
    if (const Fighter x = fighter_from(*f); x.character >= 0) s.set = x;
  if (const auto f = j.find("last"); f != j.end()) s.last = fighter_from(*f);
  return s;
}

std::string path_beside(const std::string& settings_path) {
  std::error_code ec;
  fs::path base = fs::u8path(settings_path).parent_path();
  if (base.empty()) base = fs::current_path(ec);
  return (base / "lobby_practice.json").u8string();
}
Settings load(const std::string& settings_path) {
  std::ifstream f(fs::u8path(path_beside(settings_path)), std::ios::binary);
  if (!f) return Settings();
  std::stringstream ss;
  ss << f.rdbuf();
  return from_json(ss.str());
}
bool save(const std::string& settings_path, const Settings& s) {
  const fs::path path = fs::u8path(path_beside(settings_path));
  fs::path tmp = path;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << to_json(s);
    if (!f.good()) return false;
  }
  std::error_code ec;
  fs::rename(tmp, path, ec);
  if (!ec) return true;
  fs::remove(tmp, ec);
  return false;
}

std::string buttons_name(uint16_t b) {
  static const std::pair<uint16_t, const char*> names[] = {
      {0x40, "L"}, {0x20, "R"}, {0x10, "Z"}, {0x100, "A"}, {0x200, "B"}, {0x400, "X"}, {0x800, "Y"}, {0x1000, "START"},
      {0x8, "D-Up"}, {0x4, "D-Down"}, {0x1, "D-Left"}, {0x2, "D-Right"}};
  std::string out;
  for (const auto& [bit, name] : names) if (b & bit) out += (out.empty() ? "" : "+") + std::string(name);
  return out;
}
int button_count(uint16_t b) {
  int n = 0;
  for (b &= kButtons; b; b &= (uint16_t)(b - 1)) ++n;
  return n;
}
bool buttons_ok(uint16_t b) { return !(b & ~kButtons) && (b & 0x70) && button_count(b) <= kMaxButtons; }

Listen::Result Listen::step(uint16_t held) {
  held &= kButtons;
  if (!ready) { ready = !held; return Waiting; }
  for (int k = 0; k < 13; ++k) {   // one at a time: never more than three
    const uint16_t bit = (uint16_t)(1u << k);
    if ((held & bit) && button_count(got) < kMaxButtons) got |= bit;
  }
  if (got && !held) {
    if (++quiet <= 12) return Waiting;   // a finger that slips doesn't end it
    on = false;
    return buttons_ok(got) ? Done : NeedsTrigger;
  }
  quiet = 0;
  if (!got && --left <= 0) { on = false; return Nothing; }
  return Waiting;
}

bool can_play(const Event* e, int character) { return character >= 0 && (!e || allowed(e->players, character)); }
Rival rival(const Settings& s, const Event* e) {
  Rival r;
  if (!e) return r;   // which event isn't known yet
  if (e->opponent == kNoOpponent) { r.kind = Rival::Nobody; return r; }
  if (e->opponent >= 0) { r.kind = Rival::Known; r.character = e->opponent; r.why = "the event's own"; return r; }
  const Fighter* f = s.opponent == Opponent::Set ? &s.set : s.opponent == Opponent::Last ? &s.last : nullptr;
  if (!f || f->character < 0 || !allowed(e->opponents, f->character)) return r;
  r.kind = Rival::Known;
  r.character = f->character;
  r.costume = f->costume;
  r.why = s.opponent == Opponent::Set ? "always" : f->name.empty() ? "last fought" : "last fought: " + f->name;
  return r;
}

// ---------------------------------------------------------------- the notice
namespace {
std::string ordinal(int n) {
  const int t = n % 100;
  return std::to_string(n) + (t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th");
}
}  // namespace

void News::tell(const std::string& who, const std::string& say, int face, int costume) {
  Notice n;
  n.kind = Notice::Line;
  n.title = who;
  n.say = say;
  n.face = face;
  n.costume = costume;
  n.open = Caller::kOpen;
  for (size_t i = 0; i < list_.size(); ++i)
    if (list_[i].title == who) {
      list_[i] = n;
      if (i == 0) left_ = std::max(left_, kShow);
      return;
    }
  if (list_.size() >= (size_t)kMost) list_.erase(list_.begin() + 1);
  if (list_.empty()) left_ = kShow;
  list_.push_back(n);
}

void News::step() {
  if (!list_.empty() && win_.in == Window::kAll && --left_ <= 0) {
    list_.erase(list_.begin());
    left_ = kShow;
  }
  if (!list_.empty()) {
    if (win_.label != list_[0].title) {
      win_.old = win_.label;
      win_.label = list_[0].title;
      win_.turn = win_.in > 0 ? 0 : Window::kLabel;
    }
    win_.shown = list_[0];
  }
  if (win_.turn < Window::kLabel) ++win_.turn;
  win_.note = Window::kFade;
  win_.in = std::clamp(win_.in + (list_.empty() ? -1 : 1), 0, Window::kAll);
}

// A match comes before an invitation (which stays in the lobby, and opens there), and either before news of the line.
void Caller::tell(Notice n) {
  if (n.calls || n.offers) n.count = kCount; else n.news = kNews;
  if (now_.kind == Notice::None) { now_ = std::move(n); return; }
  if (!now_.closing) {
    if (now_.kind == Notice::Turn) return;
    if (now_.kind == Notice::Invite && n.kind == Notice::Over) { next_ = std::move(n); return; }   // after it
    if (now_.kind == Notice::Invite && n.kind != Notice::Turn) return;
  }
  now_.closing = true;
  if (next_.kind == Notice::None || next_.kind == Notice::Line || n.kind == Notice::Turn) next_ = std::move(n);
}

RoomKeys::Press RoomKeys::step(uint16_t held, int busy, const uint16_t* own, int owns) {
  const uint16_t abY = held & (kA | kB | kY);
  const uint16_t k = (held & kLR) == kLR && (abY == kA || abY == kB || abY == kY) ? abY : 0;
  const bool more = (held & ~(kLR | k)) != 0;
  // Y does nothing in TM-CE's menu, but in the editors of its recordings; none of them count with the rest.
  const bool blocked = (busy & (Editor | Still | Camera)) != 0 || ((busy & Menu) != 0 && k != kY);
  Press p = None;
  if (k && !(last & k)) {
    bool theirs = blocked || (k == kY && more);
    for (int i = 0; i < owns; ++i) theirs |= own[i] == (kLR | k);
    if (theirs) pend = 0;
    else if (k == kY) { pend = 0; p = Zoom; }
    else { pend = k; t = 0; spoiled = false; }
  }
  if (pend) {
    if (more || (abY & ~pend) || busy) spoiled = true;
    if (k != pend || ++t >= kWait) {
      if (!spoiled) p = pend == kA ? Ready : NotReady;
      pend = 0;
    }
  }
  last = k;
  return p;
}

void Caller::bigger() {
  if (win_.big) { win_.big = false; return; }
  if (win_.in < Window::kAll || now_.kind != Notice::None || ending_ || !win_.keys) return;
  win_.big = true;
  bigs_ = Window::kSaid;
}

void Caller::say(const std::string& line, const std::string& news) {
  if (selects_) { win_.say = line; win_.said = Window::kSaid; return; }
  if (now_.kind != Notice::None || news.empty()) return;
  Notice n;
  n.kind = Notice::Line;
  n.title = seen_.room_name;
  n.say = news;
  tell(n);
  now_.news = Window::kSaid;
}

void Caller::answered() {
  if (now_.kind == Notice::Turn || now_.kind == Notice::Over) now_.closing = true;
  if (next_.kind == Notice::Over) next_ = Notice();
}

Caller::Go Caller::leaving() const {
  if (now_.kind == Notice::Invite && now_.calls && !now_.closing) return seen_.room >= 0 && seen_.tour < 0 ? Room : Lobby;
  return seen_.open && seen_.room >= 0 ? Room : Lobby;
}

void Caller::label(const std::string& s) {
  if (s == win_.label) return;
  win_.old = win_.label;
  win_.label = s;
  win_.turn = win_.in > 0 ? 0 : Window::kLabel;
}

Caller::Go Caller::step(const LobbySees& v, bool held, const LiveSees& live, bool under) {
  if (v.open && v.start) {   // everyone is ready: straight there, nothing to answer (the user, 2026-12-25)
    seen_ = v;
    started_ = true;
    return Room;
  }
  win_.behind(under && win_.zoom == 0);   // (big, there is nearly always one)
  const bool here = started_ && seen_.room == v.room && v.room >= 0;
  // The room's match ended, or its set did (between a set's games nothing is told).
  const bool match_ended = here && !v.match && (seen_.match || (seen_.set && !v.set));
  ended_ = match_ended ? 0 : std::min(ended_ + 1, 1 << 20);
  if (v.match && (!here || !seen_.match || (live.ready && !live.over))) over_told_ = false;   // one is on
  over_ = live.ready && live.over ? std::min(over_ + 1, 1 << 20) : 0;
  // What the match's end brings waits until its picture is over too, and has said who won.
  const bool wait = ended_ < kStream && live.ready && (!live.over || over_ < kWon - 10);
  // (A stream that stopped before the game's end doesn't hold the window once the room has left the match.)
  const bool picture = live.ready && (live.over ? over_ < kWon : v.match || ended_ < kStream);
  // The next match is on: the window goes back to it. Only then: a picture that is behind, or never got the game's end,
  // used to close the notice before anyone saw it.
  if (now_.kind == Notice::Over && v.match && live.ready && !live.over) now_.closing = true;
  const Go go = notices(v, held, wait);
  const bool told = now_.kind != Notice::None && !wait;
  const bool up = told && !now_.closing;
  // Between matches the room itself, who is ready (the user, 2026-12-26); in a match that hasn't come yet for a while.
  dark_ = v.match && !live.ready ? std::min(dark_ + 1, 1 << 20) : 0;
  const bool select = v.select && !picture && dark_ < kStarting;
  selects_ = select && !up;
  const bool want = up || (told && next_.kind != Notice::None) || picture || select;
  ending_ = picture && live.over;
  win_.keys = v.keys;
  win_.t = (win_.t + 1) & 0xFFFFFF;
  if (win_.said > 0) --win_.said;
  // A notice, or who won: small again first, then the words.
  if (told || !want || !v.keys || (ending_ && over_ > 50)) win_.big = false;
  win_.zoom = std::clamp(win_.zoom + (win_.big ? 1 : -1), 0, (int)Window::kZoom);
  bigs_ = win_.big ? std::max(0, bigs_ - 1) : 0;
  watched_ = !picture || live.over ? 0 : std::min(watched_ + 1, 1 << 20);
  if (up) {
    win_.shown = now_;
    label(live.ready && live.over && over_ < 1200 && !live.won.empty() ? live.won : now_.title);
  } else if (picture) {
    const bool tip = v.keys && !live.over && (bigs_ > 0 || (!win_.big && watched_ > kTip && watched_ <= 2 * kTip));
    label(live.over && !live.won.empty() ? live.won : !tip ? live.names : win_.big ? "L+R+Y: smaller" : "L+R+Y: bigger");
  } else if (select) {
    label(bigs_ > 0 ? "L+R+Y: smaller" : v.room_name);
  }
  if (win_.in == 0 || (up && win_.note == Window::kFade)) win_.match = select ? 0 : Window::kFade;
  else if (!up) win_.match = std::clamp(win_.match + (select ? -1 : 1), 0, (int)Window::kFade);
  if (win_.in == 0) win_.note = up ? Window::kFade : 0;
  else if (up) win_.note = std::min(win_.note + (win_.zoom == 0 ? 1 : 0), (int)Window::kFade);
  else if (want) win_.note = std::max(win_.note - 1, 0);
  if (win_.turn < Window::kLabel) ++win_.turn;
  win_.in = std::clamp(win_.in + (want ? 1 : win_.zoom == 0 ? -1 : 0), 0, (int)Window::kAll);
  return go;
}

std::string Caller::over_words(int line) {
  if (line <= 0) return "The match\nis over.";
  return "Match over.\nYou're " + (line == 1 ? std::string("next.") : ordinal(line) + ".");
}

Caller::Go Caller::notices(const LobbySees& v, bool held, bool wait) {
  if (!held) released_ = true;
  if (!v.open) { seen_ = v; return Lobby; }   // the lobby went: its page says why
  const LobbySees was = seen_;
  const bool first = !started_, same_room = was.room == v.room && !first;
  seen_ = v;
  started_ = true;
  // Out of a room they were in (kicked, or it closed): what it called for is gone.
  auto drop = [&](Notice::Kind k) {
    if (now_.kind == k) now_.closing = true;
    if (next_.kind == k) next_ = Notice();
  };
  if (!v.playing) { called_ = false; drop(Notice::Turn); }
  if (v.line != was.line || !same_room) if (v.line == 0) drop(Notice::Line);
  if (v.playing || !same_room || v.window) drop(Notice::Over);
  // Their tournament match comes before an invitation, and the way to it is the same: the lobby's page asks there.
  const std::string call = v.tour >= 0 ? "tour " + std::to_string(v.tour) : v.join.empty() ? v.invite + v.invite_event : "join " + v.join;
  // Called before they went to practise: they know. Told again when a minute is left.
  if (first && v.tour >= 0) invite_seen_ = call;
  if (v.tour < 0 || v.tour_left < 0 || v.tour_left > 60) hurried_ = false;
  else if (!hurried_) {
    hurried_ = true;
    if (now_.kind != Notice::Invite || now_.closing) invite_seen_.clear();
  }
  if (call.empty()) drop(Notice::Invite);
  if (v.playing && !called_) {
    called_ = true;
    Notice n;
    n.kind = Notice::Turn;
    n.calls = true;
    n.title = v.room_name;
    n.say = v.opponent.name.empty() ? "Your match" : "Your match\nwith " + v.opponent.name;
    // The group goes in together (a member who was playing already isn't news).
    if (!v.mate.empty() && !was.mate_in) n.say = "You and " + v.mate + "\nare up.";
    n.face = v.opponent.character;
    n.costume = v.opponent.costume;
    tell(n);
  } else if (same_room && !v.window && !v.playing && !v.set && !over_told_ && (over_ >= kWon - 10 || (!v.match && ended_ >= kSettle))) {
    // The match is over, and the way back: once its picture has said who won, whoever is still on its results; without a
    // picture, once the room has left it (and moved its line). In line too, with their place.
    over_told_ = true;
    Notice n;
    n.kind = Notice::Over;
    n.offers = true;
    n.title = v.room_name;
    n.say = over_words(v.line);
    tell(n);
    // The room is what the window goes on to: not kept from them for all of the 10 seconds.
    if (v.select && now_.kind == Notice::Over && !now_.closing) now_.count = kNews;
  } else if (same_room && !v.playing && !v.set && v.line != was.line) {
    // Their place when it changes: in the match's notice while it is there, else news.
    if (now_.kind == Notice::Over && !now_.closing) now_.say = over_words(v.line);
    else if (next_.kind == Notice::Over) next_.say = over_words(v.line);
    else if (v.line > 0 && ended_ > kSettle) {
      Notice n;
      n.kind = Notice::Line;
      n.title = v.room_name;
      n.say = v.line == 1 ? "You're next\nin line." : "You're " + ordinal(v.line) + "\nin line.";
      tell(n);
    }
  }
  // Out of its line by themselves, and still in the room (the user, 2026-12-23).
  if (same_room && was.line > 0 && v.line == 0 && !v.port && !v.playing) {
    Notice n;
    n.kind = Notice::Line;
    n.title = v.room_name;
    n.say = "You left\nthe line.";
    tell(n);
  }
  if (!first && was.room >= 0 && v.room < 0) {   // it closed, or its owner sent them out
    Notice n;
    n.kind = Notice::Out;
    n.title = was.room_name;
    n.say = "You're out\nof the room.";
    tell(n);
  }
  if (call != invite_seen_) {
    invite_seen_ = call;
    // The same in the lobby and in a room, but nobody is taken out of their room for it (its question opens on the
    // lobby's page, and going there leaves the room).
    if (!call.empty()) {
      Notice n;
      n.kind = Notice::Invite;
      n.calls = v.room < 0;
      n.offers = !n.calls;
      n.title = "Group invite";
      n.say = v.invite_name + "\ninvites you";
      if (!v.invite_event.empty()) n.title = v.invite_event;
      n.face = v.invite_face.character;
      n.costume = v.invite_face.costume;
      if (!v.join.empty()) {   // their leader takes the group into a room: each member picks a port on the lobby's page
        n.title = v.join;
        n.say = "Your group\nis going in.";
        n.face = -1;
      }
      if (v.tour >= 0) {   // in a free room too: who doesn't show up loses the set
        n.calls = true;
        n.offers = false;
        n.title = "Tournament";
        n.say = v.tour_face.name.empty() ? "Your match" : "Your match\nwith " + v.tour_face.name;
        n.face = v.tour_face.character;
        n.costume = v.tour_face.costume;
      }
      tell(n);
    }
  }
  if (now_.kind == Notice::None) { hold_ = 0; return Stay; }
  if (now_.closing) {
    hold_ = 0;
    if (--now_.open <= 0) { now_ = next_; next_ = Notice(); }
    return Stay;
  }
  if (wait && now_.open == 0) return Stay;
  if (now_.open < kOpen) { ++now_.open; return Stay; }
  if (!now_.calls && !now_.offers) {
    if (--now_.news <= 0) now_.closing = true;
    return Stay;
  }
  // The opponent may pick or change their character while it counts.
  if (now_.kind == Notice::Turn) { now_.face = v.opponent.character; now_.costume = v.opponent.costume; }
  if (now_.count > 0) --now_.count;
  hold_ = held && released_ ? hold_ + 1 : std::max(0, hold_ - 3);
  if (hold_ < kHold && now_.count > 0) return Stay;
  if (now_.offers && hold_ < kHold) { now_.closing = true; return Stay; }   // nobody has to go
  hold_ = 0;
  return now_.kind == Notice::Turn || now_.kind == Notice::Over ? Room : Lobby;
}

}  // namespace launcher::practice
