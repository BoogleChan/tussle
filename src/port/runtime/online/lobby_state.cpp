// The lobby, module lobby_state (see lobby_state.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_state.h"

#include <algorithm>
#include <set>

namespace online::lobby {
namespace {

bool fail(std::string* why, const std::string& text) {
  if (why) *why = text;
  return false;
}
// An integer member in [lo, hi]; absent is an error.
bool int_at(const json& v, const char* key, int64_t lo, int64_t hi, int64_t* out) {
  const auto it = v.find(key);
  if (it == v.end() || !it->is_number_integer()) return false;
  const int64_t x = it->get<int64_t>();
  if (x < lo || x > hi) return false;
  *out = x;
  return true;
}
bool int_at(const json& v, const char* key, int lo, int hi, int* out) {
  int64_t x = 0;
  if (!int_at(v, key, (int64_t)lo, (int64_t)hi, &x)) return false;
  *out = (int)x;
  return true;
}
bool bool_at(const json& v, const char* key, bool* out) {
  const auto it = v.find(key);
  if (it == v.end() || !it->is_boolean()) return false;
  *out = it->get<bool>();
  return true;
}
// Text: valid length, no control characters. (The game's font decides what can be drawn; the screens
// replace what it lacks, so the state keeps what was sent.)
bool text_at(const json& v, const char* key, size_t max, std::string* out, bool allow_empty = true) {
  const auto it = v.find(key);
  if (it == v.end() || !it->is_string()) return false;
  const std::string& s = it->get_ref<const std::string&>();
  if (s.size() > max || (!allow_empty && s.empty())) return false;
  for (unsigned char c : s) if (c < 0x20 || c == 0x7F) return false;
  *out = s;
  return true;
}

const char* const kStatusNames[] = {"here", "gameSettings", "portSettings", "loading", "inMatch", "away",
                                   "roomRules", "gameMode", "nameTag", "phillip", "profile"};
const char* const kSeatNames[] = {"closed", "human", "cpu", "phillip", "out"};
constexpr int kSeatKinds = 5;
// An optional integer member: absent keeps *out.
bool opt_int(const json& v, const char* key, int lo, int hi, int* out) { return !v.count(key) || int_at(v, key, lo, hi, out); }
const char* const kPhaseNames[] = {"css", "stageSelect", "match"};

}  // namespace

const char* status_name(Status s) { return kStatusNames[(int)s]; }

int set_target(SetLength s) {
  switch (s) {
    case SetLength::BestOf3: return 2;
    case SetLength::BestOf5: return 3;
    case SetLength::FirstTo3: return 3;
    case SetLength::FirstTo5: return 5;
    case SetLength::FirstTo10: return 10;
    default: return 0;
  }
}
bool status_from(const std::string& s, Status* out) {
  for (int i = 0; i < (int)(sizeof kStatusNames / sizeof *kStatusNames); ++i)
    if (s == kStatusNames[i]) { *out = (Status)i; return true; }
  return false;
}

// ---- rules ----
bool rules_valid(const Rules& r, std::string* why) {
  if ((int)r.mode < 0 || (int)r.mode > 3) return fail(why, "mode");
  if (r.time_minutes < 0 || r.time_minutes > 99) return fail(why, "time");
  if (r.stocks < 1 || r.stocks > 99) return fail(why, "stocks");
  if (r.goals < 1 || r.goals > 99) return fail(why, "goals");
  if (r.hold < 1 || r.hold > 99) return fail(why, "seconds");
  if (r.friendly_fire && !r.teams) return fail(why, "friendly fire without teams");
  if ((int)r.handicap < 0 || (int)r.handicap > 2) return fail(why, "handicap");
  if (r.damage_ratio_tenths < 5 || r.damage_ratio_tenths > 20) return fail(why, "damage ratio");
  if (r.stage_select < 0 || r.stage_select > 5) return fail(why, "stage selection");
  if (r.self_destruct != -1 && r.self_destruct != -2) return fail(why, "self-destruct");
  if (r.item_frequency < -1 || r.item_frequency > 4) return fail(why, "item frequency");
  if ((int)r.editors < 0 || (int)r.editors > 1) return fail(why, "editors");
  if ((int)r.ports_by < 0 || (int)r.ports_by > 1) return fail(why, "ports by");
  if (r.ports < 2 || r.ports > kPortsMax) return fail(why, "ports");
  if ((int)r.special < 0 || (int)r.special >= kSpecials) return fail(why, "game mode");
  if (r.iron_count < 1 || r.iron_count > kIronFighters) return fail(why, "line length");
  if ((int)r.set < 0 || (int)r.set > (int)SetLength::FirstTo10) return fail(why, "set");
  if (r.event != -1) {
    const EventKind* e = event_kind(r.event);
    if (!e || r.ports != e->ports || r.special != Special::Melee || r.set != SetLength::Off || r.teams) return fail(why, "event");
  }
  if ((int)r.rotation < 0 || (int)r.rotation > (int)Rotation::OwnerStays) return fail(why, "who plays next");
  if (r.rotation_wins < 2 || r.rotation_wins > 9) return fail(why, "wins before leaving");
  if ((int)r.stage_choice < 0 || (int)r.stage_choice > 1) return fail(why, "stage choice");
  if ((int)r.first_strike < 0 || (int)r.first_strike > 2) return fail(why, "first strike");
  if (r.random_stages.size() > 64) return fail(why, "stages");
  std::set<int> seen;
  for (int s : r.random_stages)
    if (s < 0 || s > 0xFFFF || !seen.insert(s).second) return fail(why, "stages");
  return true;
}

const EventKind* event_kind(int code) {
  static const EventKind kinds[] = {
      {0, 0, "Eggs-ercise", 4, 4, -1, 1},        {1, 0, "Training Lab", 4, 4, -1, 2},      {1, 1, "L-Cancel Training", 4, 0, -1, 1},
      {1, 2, "Ledgedash Training", 4, 0, -1, 1}, {1, 3, "Wavedash Training", 4, 0, -1, 1}, {1, 4, "Techchase Training", 2, 1, -1, 1},
      {1, 5, "Combo Training", 4, 1, -1, 1},     {1, 6, "Attack on Shield", 4, 1, 32, 1},
  };
  for (const EventKind& k : kinds) if (event_code(k.page, k.event) == code) return &k;
  return nullptr;
}

json rules_json(const Rules& r) {
  json v = {{"mode", (int)r.mode}, {"time", r.time_minutes}, {"stocks", r.stocks}, {"teams", r.teams},
          {"ff", r.friendly_fire}, {"handicap", (int)r.handicap}, {"damage", r.damage_ratio_tenths},
          {"score", r.score_display}, {"sd", r.self_destruct}, {"pause", r.pause}, {"itemFreq", r.item_frequency},
          {"items", r.items}, {"stages", r.random_stages}, {"editors", (int)r.editors}, {"ports", r.ports},
          {"portsBy", (int)r.ports_by}, {"special", (int)r.special}, {"set", (int)r.set}, {"next", (int)r.rotation},
          {"nextWins", r.rotation_wins}, {"stageSel", r.stage_select},
          {"stageChoice", r.stage_select == 5 ? 1 : 0}, {"firstStrike", (int)r.first_strike}, {"spectators", r.spectators},
          {"joining", r.joining}, {"setPs", r.set_ps_starter}, {"runback", (int)r.runback},
          {"skipResults", r.skip_results}};
  if (r.event >= 0) v["event"] = r.event;   // (only then: every other room reads as before)
  if (r.goals != Rules().goals) v["goals"] = r.goals;
  if (r.hold != Rules().hold) v["hold"] = r.hold;
  if (r.iron_loser) v["ironLoser"] = true;
  if (r.iron_hidden) v["ironHidden"] = true;
  if (r.iron_count != kIronFighters) v["ironCount"] = r.iron_count;
  if (r.iron_pick) v["ironPick"] = true;
  if (r.iron_keep_stocks) v["ironStocks"] = true;
  if (r.iron_keep_percent) v["ironPercent"] = true;
  return v;
}

bool rules_from(const json& v, Rules* out, std::string* why) {
  if (!v.is_object()) return fail(why, "rules");
  Rules r;
  int mode = 0, handicap = 0, editors = 0;
  int64_t items = 0;
  if (!int_at(v, "mode", 0, 3, &mode) || !int_at(v, "time", 0, 99, &r.time_minutes) ||
      !int_at(v, "stocks", 1, 99, &r.stocks) || !bool_at(v, "teams", &r.teams) || !bool_at(v, "ff", &r.friendly_fire) ||
      !int_at(v, "handicap", 0, 2, &handicap) || !int_at(v, "damage", 5, 20, &r.damage_ratio_tenths) ||
      !bool_at(v, "score", &r.score_display) || !int_at(v, "sd", -2, -1, &r.self_destruct) ||
      !bool_at(v, "pause", &r.pause) || !int_at(v, "itemFreq", -1, 4, &r.item_frequency) ||
      !int_at(v, "items", (int64_t)0, (int64_t)0xFFFFFFFF, &items) || !int_at(v, "editors", 0, 1, &editors) ||
      !int_at(v, "ports", 2, kPortsMax, &r.ports))
    return fail(why, "rules fields");
  // Room Rules' rows came later: missing ones keep their defaults.
  int ports_by = 0, special = 0, set = 0, rotation = 0;
  if (!opt_int(v, "portsBy", 0, 1, &ports_by) || !opt_int(v, "special", 0, kSpecials - 1, &special) ||
      !opt_int(v, "set", 0, (int)SetLength::FirstTo10, &set) || !opt_int(v, "next", 0, (int)Rotation::OwnerStays, &rotation) ||
      !opt_int(v, "nextWins", 2, 9, &r.rotation_wins) || !opt_int(v, "stageSel", 0, 5, &r.stage_select))
    return fail(why, "room rules fields");
  r.ports_by = (Editors)ports_by;
  r.special = (Special)special;
  r.set = (SetLength)set;
  r.rotation = (Rotation)rotation;
  int choice = 0, first = 0, runback = 0;
  if (!opt_int(v, "stageChoice", 0, 1, &choice) || !opt_int(v, "firstStrike", 0, 2, &first) ||
      !opt_int(v, "runback", 0, (int)Runback::Off, &runback))
    return fail(why, "room rules fields");
  r.runback = (Runback)runback;
  if (choice == 1 && r.stage_select == 0) r.stage_select = 5;   // Room Rules' old Stage choice: Strike
  r.stage_choice = r.stage_select == 5 ? StageChoice::Strike : StageChoice::Pick;
  r.first_strike = (FirstStrike)first;
  for (const char* key : {"spectators", "joining", "skipResults"}) {
    const auto it = v.find(key);
    if (it == v.end()) continue;
    if (!it->is_boolean()) return fail(why, "room rules fields");
    const std::string k = key;
    (k == "spectators" ? r.spectators : k == "joining" ? r.joining : r.skip_results) = it->get<bool>();
  }
  const auto st = v.find("stages");
  if (st == v.end() || !st->is_array() || st->size() > 64) return fail(why, "stages");
  r.random_stages.clear();   // the list is the message's (a new Rules starts with the legal stages)
  for (const auto& s : *st) {
    if (!s.is_number_integer()) return fail(why, "stages");
    r.random_stages.push_back(s.get<int>());
  }
  if (!opt_int(v, "event", -1, 999, &r.event)) return fail(why, "event");
  if (!opt_int(v, "goals", 1, 99, &r.goals)) return fail(why, "goals");
  if (!opt_int(v, "hold", 1, 99, &r.hold)) return fail(why, "seconds");
  if ((v.count("ironLoser") && !bool_at(v, "ironLoser", &r.iron_loser)) || (v.count("ironHidden") && !bool_at(v, "ironHidden", &r.iron_hidden)) ||
      (v.count("ironPick") && !bool_at(v, "ironPick", &r.iron_pick)) ||
      (v.count("ironStocks") && !bool_at(v, "ironStocks", &r.iron_keep_stocks)) || (v.count("ironPercent") && !bool_at(v, "ironPercent", &r.iron_keep_percent)) ||
      !opt_int(v, "ironCount", 1, kIronFighters, &r.iron_count))
    return fail(why, "lines of fighters");
  r.mode = (Mode)mode;
  r.handicap = (Handicap)handicap;
  r.editors = (Editors)editors;
  r.items = (uint32_t)items;
  if (v.count("setPs") && !bool_at(v, "setPs", &r.set_ps_starter)) return fail(why, "set stages");
  if (!rules_valid(r, why)) return false;
  *out = r;
  return true;
}

// ---- seats ----
bool tag_hex_ok(const std::string& hex) {
  if (hex.size() > 32 || hex.size() % 2) return false;
  for (char c : hex)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  return true;
}

json seat_json(const Seat& s) {
  json v = {{"kind", kSeatNames[(int)s.kind]}};
  if (s.kind == SeatKind::Closed) return v;
  if (!s.player.empty()) v["player"] = s.player;
  v["char"] = s.character;
  v["costume"] = s.costume;
  v["team"] = s.team;
  if (s.kind == SeatKind::Cpu) v["level"] = s.cpu_level;
  if (s.handicap) v["handicap"] = s.handicap;
  if (!s.tag.empty()) v["tag"] = s.tag;
  if (s.ready) v["ready"] = true;
  if (s.stocks) v["stocks"] = s.stocks;
  if (s.percent) v["percent"] = s.percent;
  if (is_phillip(s)) {
    v["ai"] = s.ai;
    v["aiBy"] = s.ai_by;
    if (!s.like.empty()) v["like"] = s.like;
    if (!s.ai_for.empty()) { v["aiFor"] = s.ai_for; v["aiPct"] = s.ai_pct; }
  }
  return v;
}

bool phillip_text_ok(const std::string& ai, const std::string& like) {
  if (ai.size() > 64 || like.size() > 23) return false;
  for (const std::string* t : {&ai, &like}) for (char c : *t) if (c < 0x20 || c > 0x7E) return false;
  return true;
}

std::string phillip_id(const std::string& machine, int port) { return machine + "/p" + std::to_string(port + 1); }

std::string machine_of(const std::string& id) {
  if (const std::string h = guest_host(id); !h.empty()) return h;
  const size_t n = id.size();
  if (n > 3 && id[n - 3] == '/' && id[n - 2] == 'p' && id[n - 1] >= '1' && id[n - 1] <= '9') return id.substr(0, n - 3);
  return id;
}

std::string phillip_machine(const std::vector<Seat>& seats, const Seat& s) {
  const std::string by = machine_of(s.ai_by);
  std::string first;
  for (const Seat& x : seats) {
    if (x.kind != SeatKind::Human || x.player.empty()) continue;
    const std::string m = machine_of(x.player);
    if (m == by) return by;
    if (first.empty()) first = m;
  }
  return first.empty() ? by : first;
}

std::string phillip_key(const std::vector<Seat>& seats, const Seat& s) {
  return phillip_machine(seats, s) + "|" + s.ai + "|" + std::to_string(s.character);
}

int phillip_ready(const std::vector<Seat>& seats, const Seat& s) {
  return !s.ai_for.empty() && s.ai_for == phillip_key(seats, s) ? s.ai_pct : 0;
}

bool seat_from(const json& v, Seat* out, std::string* why) {
  if (!v.is_object() || !v.count("kind") || !v["kind"].is_string()) return fail(why, "seat");
  Seat s;
  const std::string kind = v["kind"].get<std::string>();
  int k = -1;
  for (int i = 0; i < kSeatKinds; ++i) if (kind == kSeatNames[i]) k = i;
  if (k < 0) return fail(why, "seat kind");
  s.kind = (SeatKind)k;
  if (s.kind == SeatKind::Closed) { *out = s; return true; }
  if (!int_at(v, "char", kRandom, kCharacters - 1, &s.character) || !int_at(v, "costume", 0, kCostumes + kAddedCostumes - 1, &s.costume) ||
      !int_at(v, "team", 0, kTeams - 1, &s.team))
    return fail(why, "seat pick");
  if (s.kind == SeatKind::Human || s.kind == SeatKind::Phillip || s.kind == SeatKind::Out) {
    if (!text_at(v, "player", 128, &s.player, false)) return fail(why, "seat player");
  }
  if (s.kind == SeatKind::Cpu && v.count("player") && !text_at(v, "player", 128, &s.player, false)) return fail(why, "seat player");
  if (s.kind == SeatKind::Cpu && !int_at(v, "level", 1, 9, &s.cpu_level)) return fail(why, "cpu level");
  if (v.count("handicap") && !int_at(v, "handicap", 0, 9, &s.handicap)) return fail(why, "handicap");
  if (!opt_int(v, "stocks", 0, 99, &s.stocks) || !opt_int(v, "percent", 0, 999, &s.percent)) return fail(why, "seat start");
  if (v.count("tag") && (!text_at(v, "tag", 32, &s.tag) || !tag_hex_ok(s.tag))) return fail(why, "tag");
  if (v.count("ready")) {
    if (!v["ready"].is_boolean()) return fail(why, "ready");
    s.ready = v["ready"].get<bool>() && s.kind == SeatKind::Human;
  }
  if (s.kind == SeatKind::Cpu && v.count("ai")) {
    if (!text_at(v, "ai", 64, &s.ai, false) || !text_at(v, "aiBy", 128, &s.ai_by, false) ||
        (v.count("like") && !text_at(v, "like", 23, &s.like)) || !phillip_text_ok(s.ai, s.like))
      return fail(why, "phillip");
    if (v.count("aiFor") && (!text_at(v, "aiFor", 256, &s.ai_for) || !int_at(v, "aiPct", -1, 100, &s.ai_pct))) return fail(why, "phillip state");
  }
  *out = s;
  return true;
}

// ---- setup ----
json setup_json(const Setup& s) {
  json seats = json::array();
  for (const Seat& x : s.seats) seats.push_back(seat_json(x));
  return {{"match", s.match_id}, {"seed", s.seed}, {"stage", s.stage}, {"rules", rules_json(s.rules)}, {"seats", seats}};
}

bool setup_from(const json& v, Setup* out, std::string* why) {
  if (!v.is_object()) return fail(why, "setup");
  Setup s;
  int64_t seed = 0;
  if (!text_at(v, "match", 64, &s.match_id, false) || !int_at(v, "seed", (int64_t)0, (int64_t)0xFFFFFFFF, &seed) ||
      !int_at(v, "stage", 0, 0xFFFF, &s.stage))
    return fail(why, "setup fields");
  s.seed = (uint32_t)seed;
  if (!v.count("rules") || !rules_from(v["rules"], &s.rules, why)) return false;
  const auto st = v.find("seats");
  if (st == v.end() || !st->is_array() || (int)st->size() != s.rules.ports) return fail(why, "setup seats");
  for (const auto& x : *st) {
    Seat seat;
    if (!seat_from(x, &seat, why)) return false;
    if (seat.kind == SeatKind::Out) return fail(why, "setup seat");   // a sitting-out port is closed in the setup
    if (seat.kind != SeatKind::Closed && (seat.character < 0)) return fail(why, "setup character");
    s.seats.push_back(seat);
  }
  *out = s;
  return true;
}

// ---- players, guests and groups ----
std::string guest_id(const std::string& host, int n) { return host + "/g" + std::to_string(n); }

std::string guest_host(const std::string& id) {
  const size_t at = id.rfind("/g");
  if (at == std::string::npos || at == 0 || at + 3 != id.size()) return {};
  const char n = id[at + 2];
  if (n < '2' || n > (char)('1' + kGuestsMax)) return {};
  return id.substr(0, at);
}

int costumes_of(int character) {
  // External ids: Falcon, DK, Fox, G&W, Kirby, Bowser, Link, Luigi, Mario, Marth, Mewtwo, Ness, Peach, Pikachu, Ice
  // Climbers, Jigglypuff, Samus, Yoshi, Zelda, Sheik, Falco, Young Link, Dr. Mario, Roy, Pichu, Ganondorf.
  static const int kCount[kCharacters] = {6, 5, 4, 4, 6, 4, 5, 4, 5, 5, 4, 4, 5, 4, 4, 5, 5, 6, 5, 5, 4, 5, 5, 5, 4, 5};
  return character >= 0 && character < kCharacters ? kCount[character] : 1;
}

std::string group_of(const Lobby& l, const std::string& id) {
  const std::string host = guest_host(id);
  const Player* p = l.player(host.empty() ? id : host);
  if (!p) return host.empty() ? id : host;
  return p->group.empty() ? p->id : p->group;
}

std::vector<std::string> group_members(const Lobby& l, const std::string& leader) {
  std::vector<const Player*> in;
  for (const Player& p : l.players)
    if (group_of(l, p.id) == leader) in.push_back(&p);
  std::stable_sort(in.begin(), in.end(), [&](const Player* a, const Player* b) {
    if ((a->id == leader) != (b->id == leader)) return a->id == leader;
    return a->joined < b->joined;
  });
  std::vector<std::string> out;
  for (const Player* p : in) out.push_back(p->id);
  return out;
}

// ---- the lobby ----
int room_port(const Room& r, const std::string& id) {
  for (size_t i = 0; i < r.seats.size() && !id.empty(); ++i) {
    const SeatKind k = r.seats[i].kind;
    if ((k == SeatKind::Human || k == SeatKind::Out || k == SeatKind::Cpu) && r.seats[i].player == id) return (int)i;
  }
  return -1;
}

const Player* Lobby::player(const std::string& id) const {
  for (const Player& p : players) if (p.id == id) return &p;
  return nullptr;
}
Player* Lobby::player(const std::string& id) {
  for (Player& p : players) if (p.id == id) return &p;
  return nullptr;
}
const Room* Lobby::room(int id) const {
  for (const Room& r : rooms) if (r.id == id) return &r;
  return nullptr;
}
Room* Lobby::room(int id) {
  for (Room& r : rooms) if (r.id == id) return &r;
  return nullptr;
}
int Lobby::port_of(const std::string& id) const {
  const Player* p = player(id);
  if (!p || p->room < 0) return -1;
  const Room* r = room(p->room);
  if (!r) return -1;
  // Their port: playing (Human), as their own CPU, or sitting out on it.
  for (size_t i = 0; i < r->seats.size(); ++i) {
    const Seat& s = r->seats[i];
    if ((s.kind == SeatKind::Human || s.kind == SeatKind::Out || s.kind == SeatKind::Cpu) && s.player == id) return (int)i;
  }
  return -1;
}

json strike_json(const Strike& s) {
  return {{"stages", s.stages}, {"sides", {s.sides[0], s.sides[1]}}, {"turn", s.turn}, {"left", s.left}};
}

bool strike_from(const json& v, Strike* out, std::string* why) {
  Strike s;
  s.on = true;
  if (!v.is_object()) return fail(why, "strike");
  const auto st = v.find("stages");
  const auto sd = v.find("sides");
  if (st == v.end() || !st->is_array() || st->empty() || st->size() > 32) return fail(why, "strike stages");
  for (const auto& x : *st) {
    if (!x.is_number_integer() || x.get<int64_t>() < 0 || x.get<int64_t>() > 64) return fail(why, "strike stages");
    s.stages.push_back((int)x.get<int64_t>());
  }
  if (sd == v.end() || !sd->is_array() || sd->size() != 2) return fail(why, "strike sides");
  for (int k = 0; k < 2; ++k) {
    const json& side = (*sd)[(size_t)k];
    if (!side.is_array() || side.empty() || side.size() > 4) return fail(why, "strike sides");
    for (const auto& x : side) {
      if (!x.is_number_integer() || x.get<int64_t>() < 0 || x.get<int64_t>() > 5) return fail(why, "strike sides");
      s.sides[k].push_back((int)x.get<int64_t>());
    }
  }
  if (!int_at(v, "turn", 0, 1, &s.turn) || !int_at(v, "left", 0, 2, &s.left)) return fail(why, "strike turn");
  *out = s;
  return true;
}

// ---- sets ----
bool set_waiting(const Room& r, const std::string& id) { return r.set.on() && r.set.seat_of(id) < 0; }

int set_bans(SetLength s) { return s == SetLength::BestOf3 ? 1 : 0; }

std::vector<SetStep> set_steps(const SetLength s, const SetPlay& p) {
  std::vector<SetStep> out;
  if (p.game <= 1) {   // GameSetup.c:253-279: P1 strikes 1, P2 strikes 2, P1 strikes 1
    out.push_back({2, SetStepKind::Strike, 0, 1});
    out.push_back({3, SetStepKind::Strike, 1, 2});
    out.push_back({4, SetStepKind::Strike, 0, 1});
    return out;
  }
  const int w = p.prev_winner == 1 ? 1 : 0;
  if (const int bans = set_bans(s); bans > 0) out.push_back({0, SetStepKind::Strike, w, bans});
  out.push_back({(int)out.size(), SetStepKind::Stage, 1 - w, 1});
  return out;
}

std::vector<int> set_pool(const Rules& r, const SetPlay& p) {
  if (p.game <= 1) {
    const int* s = r.set_ps_starter ? kSetStartersPs : kSetStarters;
    return std::vector<int>(s, s + 5);
  }
  return std::vector<int>(std::begin(kSetStages), std::end(kSetStages));
}

uint64_t set_barred(const Rules& r, const SetPlay& p) {
  if (p.game <= 1 || p.prev_winner < 0) return 0;
  const std::vector<int>& won = p.won[1 - p.prev_winner];   // the loser's
  uint64_t bits = 0;
  if (won.empty()) return 0;
  if (r.set == SetLength::BestOf5) {   // the standard ruleset: no stage they won on in the set
    for (int s : won) if (s >= 0 && s < 64) bits |= 1ull << s;
  } else if (won.back() >= 0 && won.back() < 64) {   // Slippi's: their last win's stage
    bits |= 1ull << won.back();
  }
  return bits;
}

std::vector<int> set_open(const Rules& r, const SetPlay& p) {
  std::vector<int> taken;
  for (const auto& step : p.steps)
    for (size_t k = 3; k < step.size(); ++k) if (step[k]) taken.push_back(step[k]);
  const uint64_t barred = set_barred(r, p);
  std::vector<int> out;
  for (int s : set_pool(r, p))
    if (std::find(taken.begin(), taken.end(), s) == taken.end() && !(s < 64 && (barred >> s & 1))) out.push_back(s);
  return out;
}

json set_json(const SetPlay& p) {
  return {{"players", json::array({p.players[0], p.players[1]})}, {"wins", {p.wins[0], p.wins[1]}}, {"game", p.game},
          {"prev", p.prev_winner}, {"won", {p.won[0], p.won[1]}}, {"results", p.results}, {"steps", p.steps},
          {"members", json::array({p.members[0], p.members[1]})}, {"team", {p.team[0], p.team[1]}}};
}

bool set_from(const json& v, SetPlay* out, std::string* why) {
  SetPlay p;
  const auto ints = [](const json& a, size_t max, int lo, int hi, std::vector<int>* o) {
    if (!a.is_array() || a.size() > max) return false;
    for (const auto& x : a) {
      if (!x.is_number_integer() || x.get<int64_t>() < lo || x.get<int64_t>() > hi) return false;
      o->push_back((int)x.get<int64_t>());
    }
    return true;
  };
  if (!v.is_object() || !v.count("players") || !v["players"].is_array() || v["players"].size() != 2 ||
      !v.count("wins") || !v["wins"].is_array() || v["wins"].size() != 2 || !v.count("won") || !v["won"].is_array() ||
      v["won"].size() != 2 || !v.count("results") || !v.count("steps") || !v["steps"].is_array() || v["steps"].size() > 5)
    return fail(why, "set");
  for (int k = 0; k < 2; ++k) {
    const json& id = v["players"][(size_t)k];
    const json& w = v["wins"][(size_t)k];
    if (!id.is_string() || id.get_ref<const std::string&>().empty() || id.get_ref<const std::string&>().size() > 128 ||
        !w.is_number_integer() || w.get<int64_t>() < 0 || w.get<int64_t>() > 99 || !ints(v["won"][(size_t)k], 99, 0, 0xFFFF, &p.won[k]))
      return fail(why, "set players");
    p.players[k] = id.get<std::string>();
    p.wins[k] = (int)w.get<int64_t>();
  }
  if (p.players[0] == p.players[1] || !int_at(v, "game", 1, 199, &p.game) || !int_at(v, "prev", -1, 1, &p.prev_winner) ||
      !ints(v["results"], 199, 0, 1, &p.results))
    return fail(why, "set game");
  for (const auto& st : v["steps"]) {
    std::vector<int> step;
    if (!ints(st, 5, 0, 255, &step) || step.size() != 5) return fail(why, "set steps");
    p.steps.push_back(step);
  }
  // A side's players and colour (optional: a set of two players is its two players, no colours).
  for (int k = 0; k < 2; ++k) p.members[k] = {p.players[k]};
  if (v.count("members")) {
    const json& ms = v["members"];
    if (!ms.is_array() || ms.size() != 2) return fail(why, "set members");
    for (int k = 0; k < 2; ++k) {
      const json& side = ms[(size_t)k];
      if (!side.is_array() || side.empty() || side.size() > 6) return fail(why, "set members");
      p.members[k].clear();
      for (const auto& id : side) {
        if (!id.is_string() || id.get_ref<const std::string&>().empty() || id.get_ref<const std::string&>().size() > 128)
          return fail(why, "set members");
        p.members[k].push_back(id.get<std::string>());
      }
      if (p.members[k].front() != p.players[k]) return fail(why, "set members");
    }
  }
  if (v.count("team")) {
    const json& t = v["team"];
    if (!t.is_array() || t.size() != 2) return fail(why, "set team");
    for (int k = 0; k < 2; ++k) {
      if (!t[(size_t)k].is_number_integer() || t[(size_t)k].get<int64_t>() < -1 || t[(size_t)k].get<int64_t>() >= kTeams)
        return fail(why, "set team");
      p.team[k] = (int)t[(size_t)k].get<int64_t>();
    }
    if ((p.team[0] < 0) != (p.team[1] < 0) || (p.team[0] >= 0 && p.team[0] == p.team[1])) return fail(why, "set team");
  }
  *out = p;
  return true;
}

// ---- the tournament ----
json tour_settings_json(const tour::Settings& s) {
  return {s.format, (int)s.reset, (int)s.third, s.rounds, (int)s.twice, s.pool, s.advance, (int)s.after_single, (int)s.by_entering,
          (int)s.by_hand, s.fill, s.set, s.from, s.longer, s.at_once, s.show_up, (int)s.free_rooms, (int)s.play_ai};
}
bool tour_settings_from(const json& v, tour::Settings* out) {
  if (!v.is_array() || v.size() < 18 || v.size() > 64) return false;
  int n[18];
  for (size_t i = 0; i < 18; ++i) {
    if (!v[i].is_number_integer() || v[i].get<int64_t>() < 0 || v[i].get<int64_t>() > 999) return false;
    n[i] = (int)v[i].get<int64_t>();
  }
  tour::Settings s;
  s.format = n[0]; s.reset = n[1]; s.third = n[2]; s.rounds = n[3]; s.twice = n[4]; s.pool = n[5]; s.advance = n[6]; s.after_single = n[7];
  s.by_entering = n[8]; s.by_hand = n[9]; s.fill = n[10]; s.set = n[11]; s.from = n[12]; s.longer = n[13]; s.at_once = n[14]; s.show_up = n[15];
  s.free_rooms = n[16]; s.play_ai = n[17];
  if (!tour::settings_ok(s)) return false;
  *out = s;
  return true;
}
json tour_json(const Tournament& t) {
  json list = json::array(), calls = json::array();
  for (const tour::Entrant& e : t.list) {
    json x = {{"id", e.id}, {"n", e.name}};
    if (e.sits) x["sits"] = true;
    if (e.ai) { x["ai"] = e.preset; x["char"] = e.character; x["costume"] = e.costume; if (e.fill) x["fill"] = true; }
    list.push_back(x);
  }
  for (const tour::Call& c : t.calls)
    calls.push_back({c.match, c.room, (int)c.stood[0] | (int)c.stood[1] << 1 | (int)c.playing << 2, c.left, c.games[0], c.games[1]});
  json v = {{"set", tour_settings_json(t.set)}, {"rules", rules_json(t.rules)}, {"rulesName", t.rules_name}, {"list", list},
            {"started", t.started}, {"serial", t.serial}, {"nextAi", t.next_ai}};
  if (!t.log.empty()) v["log"] = tour::log_text(t.log);
  if (!t.calls.empty()) v["calls"] = calls;
  return v;
}
bool tour_from(const json& v, Tournament* out, std::string* why) {
  Tournament t;
  std::string log;
  if (!v.is_object() || !v.count("set") || !tour_settings_from(v["set"], &t.set) || !v.count("rules") || !rules_from(v["rules"], &t.rules, why) ||
      !text_at(v, "rulesName", kNameMax, &t.rules_name) || !v.count("list") || !v["list"].is_array() || v["list"].size() > (size_t)(kPlayersMax + tour::kEntrantsMax) ||
      !bool_at(v, "started", &t.started) || !int_at(v, "serial", 0, 0x7FFFFFFF, &t.serial) || !int_at(v, "nextAi", 1, 0x7FFFFFFF, &t.next_ai))
    return fail(why, "tournament");
  std::set<std::string> ids;
  for (const auto& x : v["list"]) {
    tour::Entrant e;
    if (!x.is_object() || !text_at(x, "id", 128, &e.id, false) || !text_at(x, "n", kNameMax, &e.name) || !ids.insert(e.id).second ||
        (x.count("sits") && !bool_at(x, "sits", &e.sits)))
      return fail(why, "entrant");
    e.ai = tour::ai_id(e.id);
    if (e.ai && (!text_at(x, "ai", 64, &e.preset, false) || !phillip_text_ok(e.preset, "") || !int_at(x, "char", 0, kCharacters - 1, &e.character) ||
                 !int_at(x, "costume", 0, kCostumes - 1, &e.costume) || (x.count("fill") && !bool_at(x, "fill", &e.fill))))
      return fail(why, "entrant's Phillip");
    t.list.push_back(e);
  }
  if (t.started && ((int)t.list.size() < tour::minimum(t.set) || (int)t.list.size() > tour::kEntrantsMax)) return fail(why, "entrants");
  if (v.count("log") && (!text_at(v, "log", 4096 * 4, &log) || !tour::log_from(log, &t.log))) return fail(why, "tournament's results");
  for (const tour::Result& r : t.log) if (r.match < 0 && r.side >= (int)t.list.size()) return fail(why, "tournament's results");
  if (const auto cs = v.find("calls"); cs != v.end()) {
    if (!cs->is_array() || cs->size() > (size_t)kRoomsMax) return fail(why, "calls");
    for (const auto& x : *cs) {
      if (!x.is_array() || x.size() < 6) return fail(why, "call");
      for (size_t i = 0; i < 6; ++i) if (!x[i].is_number_integer() || x[i].get<int64_t>() < -1 || x[i].get<int64_t>() > 0x7FFFFFFF) return fail(why, "call");
      tour::Call c;
      c.match = x[0].get<int>(); c.room = x[1].get<int>();
      const int f = x[2].get<int>();
      c.stood[0] = f & 1; c.stood[1] = f & 2; c.playing = f & 4;
      c.left = std::min(x[3].get<int>(), 3600);
      for (size_t k = 0; k < 2; ++k) c.games[k] = std::clamp(x[4 + k].get<int>(), 0, 99);
      t.calls.push_back(c);
    }
  }
  *out = std::move(t);
  return true;
}

// The run, for every game: with hidden lines only the fighters already shown, so that nobody can read the rest; while the
// lines are picked none of them.
json iron_json(const Iron& n, bool hidden) {
  json rows = json::array();
  for (const IronRow& w : n.rows) {
    if (!w.on) { rows.push_back(nullptr); continue; }
    std::vector<int> line = n.picking ? std::vector<int>() : w.line;
    if (hidden && (int)line.size() > w.at + 1) line.resize((size_t)w.at + 1);
    json x = {{"who", w.who}, {"line", line}, {"n", w.count}, {"at", w.at}};
    if (w.out) x["out"] = true;
    if (w.quit) x["quit"] = true;
    if (w.stocks) x["stocks"] = w.stocks;
    if (w.percent) x["percent"] = w.percent;
    if (n.picking && w.picked) x["picked"] = w.picked;
    if (n.picking && w.done) x["done"] = true;
    rows.push_back(x);
  }
  json v = {{"serial", n.serial}, {"rows", rows}};
  if (n.started) v["started"] = true;
  if (n.picking) v["picking"] = true;
  if (n.playing >= 0) v["playing"] = n.playing;
  if (n.end_serial) v["end"] = {n.end_serial, n.end_run, n.end_how, n.win, n.lose};
  return v;
}

bool iron_from(const json& v, int ports, Iron* out, std::string* why) {
  Iron n;
  if (!v.is_object() || !int_at(v, "serial", 0, 0x7FFFFFFF, &n.serial) || (v.count("started") && !bool_at(v, "started", &n.started)) ||
      (v.count("picking") && !bool_at(v, "picking", &n.picking)) ||
      !opt_int(v, "playing", -1, 0x7FFFFFFF, &n.playing) || !v.count("rows") || !v["rows"].is_array() || (int)v["rows"].size() > ports)
    return fail(why, "run");
  for (const auto& x : v["rows"]) {
    IronRow w;
    if (!x.is_null()) {
      w.on = true;
      if (!x.is_object() || !text_at(x, "who", 128, &w.who) || !int_at(x, "n", 1, kIronFighters, &w.count) || !int_at(x, "at", 0, w.count, &w.at) ||
          (x.count("out") && !bool_at(x, "out", &w.out)) || (x.count("quit") && !bool_at(x, "quit", &w.quit)) ||
          !opt_int(x, "stocks", 0, 99, &w.stocks) || !opt_int(x, "percent", 0, 999, &w.percent) ||
          !opt_int(x, "picked", 0, w.count, &w.picked) || (x.count("done") && !bool_at(x, "done", &w.done)) || !x.count("line") ||
          !x["line"].is_array() || (int)x["line"].size() > w.count || (n.picking ? !x["line"].empty() : (int)x["line"].size() < std::min(w.at + 1, w.count)))
        return fail(why, "run's line");
      std::set<int> seen;
      for (const auto& c : x["line"]) {
        if (!c.is_number_integer() || c.get<int64_t>() < 0 || c.get<int64_t>() >= kCharacters || !seen.insert(c.get<int>()).second) return fail(why, "run's line");
        w.line.push_back(c.get<int>());
      }
    }
    n.rows.push_back(w);
  }
  if (const auto e = v.find("end"); e != v.end()) {
    if (!e->is_array() || e->size() != 5) return fail(why, "run's end");
    for (const auto& k : *e) if (!k.is_number_integer() || k.get<int64_t>() < 0 || k.get<int64_t>() > 0x7FFFFFFF) return fail(why, "run's end");
    n.end_serial = (*e)[0].get<int>(); n.end_run = (*e)[1].get<int>(); n.end_how = std::min((*e)[2].get<int>(), 2);
    n.win = (unsigned)(*e)[3].get<int>() & 0xFFFF; n.lose = (unsigned)(*e)[4].get<int>() & 0xFFFF;
  }
  *out = std::move(n);
  return true;
}

bool username_ok(const std::string& s) {
  if (s.empty() || s.size() > kUserMax) return false;
  for (const char c : s)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
  return true;
}

json lobby_json(const Lobby& l) {
  json players = json::array();
  for (const Player& p : l.players) {
    json x = {{"id", p.id}, {"name", p.name}, {"room", p.room}, {"status", status_name(p.status)}, {"joined", p.joined}};
    if (p.color != kNoColor) x["color"] = p.color;
    if (p.character != kNone) { x["char"] = p.character; x["costume"] = p.costume; }
    if (!p.group.empty()) x["group"] = p.group;
    if (!p.practice.empty()) x["practice"] = p.practice;
    if (!p.user.empty()) x["user"] = p.user;
    if ((p.status == Status::Phillip || p.status == Status::Profile) && p.adjusts >= 0) x["adjusts"] = p.adjusts;
    players.push_back(x);
  }
  json invites = json::array();
  for (const Invite& i : l.invites) invites.push_back({{"from", i.from}, {"to", i.to}});
  json joins = json::array();
  for (const GroupJoin& j : l.joins) joins.push_back({{"leader", j.leader}, {"room", j.room}, {"members", j.members}, {"ports", j.ports}});
  json rooms = json::array();
  for (const Room& r : l.rooms) {
    json seats = json::array();
    for (const Seat& s : r.seats) seats.push_back(seat_json(s));
    json room = {{"id", r.id}, {"name", r.name}, {"owner", r.owner}, {"rules", rules_json(r.rules)},
                 {"seats", seats}, {"phase", kPhaseNames[(int)r.phase]}};
    if (r.phase == Phase::Match) room["setup"] = setup_json(r.setup);
    if (r.set.on()) room["setPlay"] = set_json(r.set);
    if (!r.set_winner.empty()) room["setWinner"] = r.set_winner;
    if (r.set_end.serial != 0)
      room["setEnd"] = {{"serial", r.set_end.serial}, {"win", r.set_end.win}, {"lose", r.set_end.lose},
                        {"wins", {r.set_end.wins[0], r.set_end.wins[1]}}, {"target", r.set_end.target}};
    if (r.strike.on) room["strike"] = strike_json(r.strike);
    if (!r.last_winners.empty()) room["lastWinners"] = r.last_winners;
    room["pickPort"] = r.pick_port;
    room["forcedStage"] = r.forced_stage;
    room["turnPort"] = r.turn_port;
    room["ordered"] = r.ordered;
    if (!r.back.empty()) room["back"] = r.back;
    if (!r.results.empty()) room["results"] = r.results;
    if (!r.line.empty()) room["line"] = r.line;
    if (!r.leaving.empty()) room["leaving"] = r.leaving;
    if (!r.passed.empty()) room["passed"] = r.passed;
    if (!r.asked.empty()) {
      json asked = json::array();
      for (const Asked& a : r.asked) {
        asked.push_back({{"player", a.player}, {"by", a.by}, {"port", a.port}});
        if (a.no) asked.back()["no"] = true;
      }
      room["asked"] = asked;
    }
    if (!r.runs.empty()) {
      json runs = json::array();
      for (const Room::Run& x : r.runs) runs.push_back({{"id", x.id}, {"wins", x.wins}, {"games", x.games}});
      room["runs"] = runs;
    }
    if (r.match >= 0) room["match"] = r.match;
    if (!r.runner.empty()) room["runner"] = r.runner;
    if (r.iron.serial > 0) room["iron"] = iron_json(r.iron, r.rules.iron_hidden);
    rooms.push_back(room);
  }
  json all = {{"v", kVersion}, {"code", l.code}, {"owner", l.owner}, {"rev", l.rev}, {"max", l.max_players},
          {"mode", l.mode}, {"name", l.name}, {"roomsByOwner", l.rooms_by_owner}, {"rulesByAnyone", l.rules_by_anyone},
          {"chat", l.chat}, {"music", l.music}, {"players", players}, {"rooms", rooms}, {"nextJoin", l.next_join}, {"nextRoom", l.next_room},
          {"invites", invites}, {"joins", joins}};
  if (l.tournament()) all["tour"] = tour_json(l.tour);   // (only then: every other lobby reads as before)
  if (l.file_sync) all["fileSync"] = true;               // (the same)
  return all;
}

bool lobby_from(const json& v, Lobby* out, std::string* why) {
  if (!v.is_object()) return fail(why, "lobby");
  Lobby l;
  int version = 0;
  int64_t rev = 0, next_join = 0, next_room = 0;
  if (!int_at(v, "v", kVersion, kVersion, &version)) return fail(why, "version");
  if (!text_at(v, "code", 16, &l.code) || !text_at(v, "owner", 128, &l.owner, false) ||
      !int_at(v, "rev", (int64_t)0, (int64_t)9007199254740991LL, &rev) || !int_at(v, "max", 2, kPlayersMax, &l.max_players) ||
      !text_at(v, "mode", 32, &l.mode) || !int_at(v, "nextJoin", (int64_t)0, (int64_t)0xFFFFFFFF, &next_join) ||
      !int_at(v, "nextRoom", (int64_t)1, (int64_t)0xFFFFFFFF, &next_room))
    return fail(why, "lobby fields");
  // The settings came after the first states: missing ones keep their defaults.
  if ((v.count("name") && !text_at(v, "name", kNameMax, &l.name)) ||
      (v.count("roomsByOwner") && !bool_at(v, "roomsByOwner", &l.rooms_by_owner)) ||
      (v.count("rulesByAnyone") && !bool_at(v, "rulesByAnyone", &l.rules_by_anyone)) ||
      (v.count("chat") && !bool_at(v, "chat", &l.chat)) ||
      (v.count("fileSync") && !bool_at(v, "fileSync", &l.file_sync)) ||
      (v.count("music") && !text_at(v, "music", kMusicMax, &l.music)))
    return fail(why, "lobby settings");
  if (l.tournament() && v.count("tour") && !tour_from(v["tour"], &l.tour, why)) return false;
  l.rev = (uint64_t)rev;
  l.next_join = (uint32_t)next_join;
  l.next_room = (uint32_t)next_room;
  const auto ps = v.find("players");
  if (ps == v.end() || !ps->is_array() || (int)ps->size() > l.max_players) return fail(why, "players");
  std::set<std::string> ids;
  for (const auto& x : *ps) {
    Player p;
    std::string status;
    int64_t joined = 0;
    if (!x.is_object() || !text_at(x, "id", 128, &p.id, false) || !text_at(x, "name", kNameMax, &p.name) ||
        !int_at(x, "room", -1, 0x7FFFFFFF, &p.room) || !text_at(x, "status", 16, &status) || !status_from(status, &p.status) ||
        !int_at(x, "joined", (int64_t)0, (int64_t)0xFFFFFFFF, &joined) || !ids.insert(p.id).second)
      return fail(why, "player");
    p.joined = (uint32_t)joined;
    // The player's card and group came after the first states: missing ones keep their defaults.
    int64_t color = kNoColor;
    if (x.count("color") && !int_at(x, "color", (int64_t)0, (int64_t)0xFFFFFF, &color)) return fail(why, "player color");
    p.color = (int)color;
    if (x.count("char") && (!int_at(x, "char", kNone, kCharacters - 1, &p.character) ||
                            !int_at(x, "costume", 0, kCostumes + kAddedCostumes - 1, &p.costume)))
      return fail(why, "player character");
    if (x.count("group") && !text_at(x, "group", 128, &p.group)) return fail(why, "player group");
    if (x.count("practice") && !text_at(x, "practice", kPracticeMax, &p.practice)) return fail(why, "player practice");
    if (x.count("user") && (!text_at(x, "user", kUserMax, &p.user) || !username_ok(p.user))) return fail(why, "player username");
    int64_t adjusts = -1;
    if (x.count("adjusts") && !int_at(x, "adjusts", (int64_t)0, (int64_t)(kPortsMax - 1), &adjusts)) return fail(why, "player adjusts");
    p.adjusts = (int)adjusts;
    l.players.push_back(p);
  }
  if (!ids.count(l.owner)) return fail(why, "owner");
  for (const Player& p : l.players) {
    const std::string host = guest_host(p.id);
    if (!host.empty() && (!ids.count(host) || !p.group.empty())) return fail(why, "guest");
    if (!p.group.empty() && (!ids.count(p.group) || is_guest(p.group))) return fail(why, "player group");
  }
  if (const auto iv = v.find("invites"); iv != v.end()) {
    if (!iv->is_array() || iv->size() > (size_t)kPlayersMax * 2) return fail(why, "invites");
    for (const auto& x : *iv) {
      Invite i;
      if (!x.is_object() || !text_at(x, "from", 128, &i.from, false) || !text_at(x, "to", 128, &i.to, false) ||
          !ids.count(i.from) || !ids.count(i.to))
        return fail(why, "invite");
      l.invites.push_back(i);
    }
  }
  if (const auto js = v.find("joins"); js != v.end()) {
    if (!js->is_array() || js->size() > (size_t)kPlayersMax) return fail(why, "joins");
    for (const auto& x : *js) {
      GroupJoin j;
      if (!x.is_object() || !text_at(x, "leader", 128, &j.leader, false) || !ids.count(j.leader) ||
          !int_at(x, "room", 1, 0x7FFFFFFF, &j.room))
        return fail(why, "group join");
      const auto ms = x.find("members");
      const auto pt = x.find("ports");
      if (ms == x.end() || pt == x.end() || !ms->is_array() || !pt->is_array() || ms->size() != pt->size() ||
          ms->size() > (size_t)kGroupMax)
        return fail(why, "group join");
      for (size_t k = 0; k < ms->size(); ++k) {
        const auto& id = (*ms)[k];
        const auto& port = (*pt)[k];
        if (!id.is_string() || !ids.count(id.get<std::string>()) || !port.is_number_integer() ||
            port.get<int>() < -1 || port.get<int>() >= kPortsMax)
          return fail(why, "group join");
        j.members.push_back(id.get<std::string>());
        j.ports.push_back(port.get<int>());
      }
      l.joins.push_back(j);
    }
  }
  const auto rs = v.find("rooms");
  if (rs == v.end() || !rs->is_array() || rs->size() > kRoomsMax) return fail(why, "rooms");
  std::set<int> room_ids;
  for (const auto& x : *rs) {
    Room r;
    std::string phase;
    if (!x.is_object() || !int_at(x, "id", 1, 0x7FFFFFFF, &r.id) || !room_ids.insert(r.id).second ||
        !text_at(x, "name", kNameMax, &r.name) || !text_at(x, "owner", 128, &r.owner) || !text_at(x, "phase", 16, &phase))
      return fail(why, "room");
    if (!x.count("rules") || !rules_from(x["rules"], &r.rules, why)) return false;
    int p = -1;
    for (int i = 0; i < 3; ++i) if (phase == kPhaseNames[i]) p = i;
    if (p < 0) return fail(why, "room phase");
    r.phase = (Phase)p;
    const auto st = x.find("seats");
    if (st == x.end() || !st->is_array() || (int)st->size() != r.rules.ports) return fail(why, "room seats");
    for (const auto& s : *st) {
      Seat seat;
      if (!seat_from(s, &seat, why)) return false;
      if ((seat.kind == SeatKind::Human || seat.kind == SeatKind::Out) && !ids.count(seat.player)) return fail(why, "seat player unknown");
      r.seats.push_back(seat);
    }
    if (r.phase == Phase::Match && (!x.count("setup") || !setup_from(x["setup"], &r.setup, why))) return false;
    if (x.count("setPlay") && !set_from(x["setPlay"], &r.set, why)) return false;
    if (x.count("setWinner") && !text_at(x, "setWinner", 128, &r.set_winner)) return fail(why, "set winner");
    if (x.count("setEnd")) {
      const json& e = x["setEnd"];
      int win = 0, lose = 0;
      if (!e.is_object() || !int_at(e, "serial", 0, 0x7FFFFFFF, &r.set_end.serial) ||
          !int_at(e, "win", 0, 0xFFFF, &win) || !int_at(e, "lose", 0, 0xFFFF, &lose) ||
          !int_at(e, "target", 0, 99, &r.set_end.target) || !e.count("wins") || !e["wins"].is_array() ||
          e["wins"].size() != 2 || !e["wins"][0].is_number_integer() || !e["wins"][1].is_number_integer())
        return fail(why, "set end");
      r.set_end.win = (unsigned)win;
      r.set_end.lose = (unsigned)lose;
      for (int k = 0; k < 2; ++k) r.set_end.wins[k] = std::clamp(e["wins"][(size_t)k].get<int>(), 0, 99);
    }
    if (x.count("strike") && !strike_from(x["strike"], &r.strike, why)) return false;
    if (!opt_int(x, "pickPort", -1, kPortsMax - 1, &r.pick_port) || !opt_int(x, "forcedStage", -1, 0xFFFF, &r.forced_stage) ||
        !opt_int(x, "turnPort", -1, kPortsMax - 1, &r.turn_port) || !opt_int(x, "ordered", -1, 255, &r.ordered))
      return fail(why, "room stage selection");
    if (const auto lw = x.find("lastWinners"); lw != x.end()) {
      if (!lw->is_array() || lw->size() > 6) return fail(why, "last winners");
      for (const auto& e : *lw) {
        if (!e.is_string() || e.get_ref<const std::string&>().size() > 128) return fail(why, "last winners");
        r.last_winners.push_back(e.get<std::string>());
      }
    }
    if (const auto bk = x.find("back"); bk != x.end()) {
      if (!bk->is_array() || bk->size() > 6) return fail(why, "back");
      for (const auto& e : *bk) {
        if (!e.is_string() || e.get_ref<const std::string&>().size() > 128) return fail(why, "back");
        r.back.push_back(e.get<std::string>());
      }
    }
    if (const auto rs = x.find("results"); rs != x.end()) {
      if (!rs->is_array() || rs->size() > 6) return fail(why, "results");
      for (const auto& e : *rs) {
        if (!e.is_string() || e.get_ref<const std::string&>().size() > 128) return fail(why, "results");
        r.results.push_back(e.get<std::string>());
      }
    }
    for (const auto& [key, list] : {std::pair<const char*, std::vector<std::string>*>{"line", &r.line}, {"leaving", &r.leaving}, {"passed", &r.passed}}) {
      const auto it = x.find(key);
      if (it == x.end()) continue;
      if (!it->is_array() || it->size() > (size_t)kPlayersMax) return fail(why, key);
      for (const auto& e : *it) {
        if (!e.is_string() || !ids.count(e.get<std::string>())) return fail(why, key);
        list->push_back(e.get<std::string>());
      }
    }
    if (const auto as = x.find("asked"); as != x.end()) {
      if (!as->is_array() || as->size() > (size_t)kPortsMax) return fail(why, "asked");
      for (const auto& e : *as) {
        Asked a;
        if (!e.is_object() || !text_at(e, "player", 128, &a.player, false) || !text_at(e, "by", 128, &a.by) || !ids.count(a.player) ||
            !int_at(e, "port", 0, r.rules.ports - 1, &a.port) || (e.count("no") && !bool_at(e, "no", &a.no)))
          return fail(why, "asked");
        r.asked.push_back(a);
      }
    }
    if (const auto rn = x.find("runs"); rn != x.end()) {
      if (!rn->is_array() || rn->size() > (size_t)kPortsMax) return fail(why, "runs");
      for (const auto& e : *rn) {
        Room::Run run;
        if (!e.is_object() || !text_at(e, "id", 128, &run.id, false) || !int_at(e, "wins", 0, 9999, &run.wins) ||
            !int_at(e, "games", 0, 9999, &run.games))
          return fail(why, "runs");
        r.runs.push_back(run);
      }
    }
    if (!opt_int(x, "match", 0, 0xFFFF, &r.match)) return fail(why, "room's match");
    if (r.match >= 0 && r.seats.size() != 2) return fail(why, "room's match");
    if (x.count("runner") && (!text_at(x, "runner", 128, &r.runner) || !ids.count(r.runner))) return fail(why, "runner");
    if (x.count("iron") && !iron_from(x["iron"], r.rules.ports, &r.iron, why)) return false;
    l.rooms.push_back(r);
  }
  for (const Player& p : l.players)
    if (p.room >= 0 && !room_ids.count(p.room)) return fail(why, "player's room");
  *out = std::move(l);
  return true;
}

std::string next_owner(const Lobby& l, const std::string& leaving) {
  const Player* best = nullptr;
  for (const Player& p : l.players)   // a guest has no connection of its own: never the lobby's
    if (p.id != leaving && !is_guest(p.id) && (!best || p.joined < best->joined)) best = &p;
  return best ? best->id : std::string();
}

bool in_menus(const Room& r, const Player& p) {
  if (p.room != r.id) return false;
  if (p.status == Status::Phillip && p.adjusts >= 0)
    return p.adjusts < (int)r.seats.size() &&
           (r.seats[(size_t)p.adjusts].kind == SeatKind::Cpu || r.seats[(size_t)p.adjusts].kind == SeatKind::Phillip);
  return p.status == Status::GameSettings || p.status == Status::RoomRules || p.status == Status::GameMode ||
         p.status == Status::Phillip || p.status == Status::Profile;
}

std::string start_blocker(const Lobby& l, const Room& r) {
  if (r.phase != Phase::Css) return "not on the character select";
  if (r.rules.special == Special::Ironman && r.match < 0 && r.iron.picking) return "the lines are being picked";
  int fighters = 0;
  std::set<int> teams;
  for (size_t i = 0; i < r.seats.size(); ++i)
    if (const Seat& s = r.seats[i]; s.kind == SeatKind::Human && seat_plays(r, i) && on_results(r, s.player))
      if (const Player* p = l.player(s.player)) return "waiting for " + p->name + " to leave the results";
  for (size_t i = 0; i < r.seats.size(); ++i) {
    const Seat& s = r.seats[i];
    if (!seat_plays(r, i)) continue;   // a closed port, or a player sitting out, as in VS mode; Ironman: not in the run
    if (r.rules.special == Special::Stadium && s.kind != SeatKind::Human) continue;   // no turns for CPUs: they sit out
    if (s.character == kNone) {
      const Player* p = s.kind == SeatKind::Human ? l.player(s.player) : nullptr;   // (a player's own CPU reads "A CPU")
      return (p ? p->name : std::string(s.kind == SeatKind::Cpu && !is_phillip(s) ? "A CPU" : "Phillip")) + " has no character";
    }
    if (is_phillip(s) && r.rules.set == SetLength::Off) {   // (a set's game leaves him out)
      if (s.character == kRandom) return "Phillip can't play Random";
      const int pct = phillip_ready(r.seats, s);
      if (pct < 0) return "Phillip's AI didn't download";
      if (pct < 100) return "Phillip's AI is downloading";
    }
    ++fighters;
    teams.insert(s.team);
  }
  // Anyone in the room, seated or sitting out, who is in settings or loading holds the Start.
  for (const Player& p : l.players)
    if (p.room == r.id && blocks_start(p.status)) {
      if (p.status == Status::Phillip && p.adjusts >= 0) {
        if (in_menus(r, p)) return p.name + " is adjusting a CPU";
        continue;   // that CPU was turned off
      }
      if (p.status == Status::Profile) return p.name + " is choosing a profile";
      return p.name + (p.status == Status::Loading ? " is loading" : " is in the settings");
    }
  if (const EventKind* e = event_kind(r.rules.event)) {
    if (fighters < e->least) return "someone to practise on is needed";
  } else if (fighters < 2) return r.rules.special == Special::Stadium ? "two players are needed" : "two fighters are needed";
  if (r.rules.teams && r.rules.special != Special::Stadium && teams.size() < 2) return "two teams are needed";
  return {};
}

bool iron_sits(const Room& r, size_t port) {
  if (r.rules.special != Special::Ironman || r.match >= 0 || !fights(r.seats[port].kind)) return false;
  return port >= r.iron.rows.size() || !r.iron.rows[port].live();
}

bool iron_can_forfeit(const Room& r, const std::string& id) {
  if (r.rules.special != Special::Ironman || r.match >= 0 || r.iron.picking || r.phase == Phase::StageSelect || plays_now(r, id)) return false;
  int mine = -1, others = 0;
  for (size_t i = 0; i < r.seats.size(); ++i) {
    if (!seat_plays(r, i)) continue;
    if (r.seats[i].kind == SeatKind::Human && r.seats[i].player == id) mine = (int)i;
    else ++others;
  }
  return mine >= 0 && others > 0;
}

int line_place(const Room& r, const std::string& id) {
  for (size_t i = 0; i < r.line.size(); ++i) if (r.line[i] == id) return (int)i + 1;
  return 0;
}

bool plays_now(const Room& r, const std::string& id) {
  if (id.empty()) return false;
  if (!r.runner.empty() && r.runner == id && r.phase != Phase::Css)   // their PC plays two Phillips' match
    return std::find(r.back.begin(), r.back.end(), id) == r.back.end();
  if (r.phase == Phase::StageSelect) {
    if (r.set.on()) return r.set.seat_of(id) >= 0;   // a set's game: its two players alone
    for (size_t i = 0; i < r.seats.size(); ++i) if (seat_plays(r, i) && !is_phillip(r.seats[i]) && r.seats[i].player == id) return true;
    return false;
  }
  if (r.phase != Phase::Match) return false;
  if (std::find(r.back.begin(), r.back.end(), id) != r.back.end()) return false;
  if (stood_by(r, id)) return false;
  // (A port of theirs that Phillip plays: they are free meanwhile.)
  for (const Seat& s : r.setup.seats) if (fights(s.kind) && !is_phillip(s) && s.player == id) return true;
  return false;
}

bool on_results(const Room& r, const std::string& id) {
  if (id.empty()) return false;
  if (std::find(r.results.begin(), r.results.end(), id) != r.results.end()) return true;
  if (r.phase != Phase::Match || r.back.empty()) return false;
  if (std::find(r.back.begin(), r.back.end(), id) != r.back.end()) return false;
  for (const Seat& s : r.setup.seats) if (s.kind == SeatKind::Human && s.player == id) return true;
  return false;
}

bool stood_by(const Room& r, const std::string& id) {
  if (r.phase != Phase::Match || id.empty()) return false;
  bool in_match = false;
  for (const Seat& s : r.setup.seats) if (s.kind == SeatKind::Human && s.player == id) in_match = true;
  if (!in_match) return false;
  for (const Seat& s : r.seats) if (s.kind == SeatKind::Out && s.player == id) return true;
  return false;
}

}  // namespace online::lobby
