/* The YouGame lobby's room on VS mode's select (slippi-crt-recomp): the game's way to the host's lobby
 * (port/runtime/online/lobby_service.h). The screens are in mn/mncharsel.c and mn/mnstagesel.c (under
 * MU_NATIVE). Nothing here runs without a lobby: with no host lobby, mu_lobby_info answers 0 and the
 * select stays vanilla's. Design: docs/lobby-design-2026-12-18.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include <string.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include "mu_shim.h"
#include "mu_native.h"
#include "mu_contest_news.h"

static int lobby_mode;
static int lobby_event;  /* what lobby_mode is of is a room's event */
static int event_left;   /* the select or match lobby_mode ended with was a room's event */

int mu_lobby_info(MuLobbyInfo* out)
{
    MuLobbyView v;
    int i;
    if (out == NULL || mu_host == NULL || mu_host->lobby_view == NULL) return 0;
    memset(&v, 0, sizeof v);
    if (!mu_host->lobby_view(&v)) return 0;
    memset(out, 0, sizeof *out);
    out->rev = v.rev;
    out->event = mu_host->version >= 64 ? v.event : -1;
    out->local_port = v.local_port;
    out->hand_port = v.hand_port;
    out->own_port = v.own_port;
    out->ports = v.ports;
    out->phase = v.phase;
    out->teams = v.teams;
    out->can_start = v.can_start;
    out->net = v.net;
    out->stage = v.stage;
    out->seed = v.seed;
    out->rule_mode = v.rule_mode;
    out->rule_time = v.rule_time;
    out->rule_stocks = v.rule_stocks;
    out->rule_handicap = v.rule_handicap;
    out->rule_damage = v.rule_damage;
    out->rule_stage_sel = v.rule_stage_sel;
    out->may_edit = v.may_edit;
    out->is_owner = v.is_owner;
    out->room_ports = v.room_ports;
    out->room_editors = v.room_editors;
    out->room_ports_by = v.room_ports_by;
    out->room_set = v.room_set;
    out->room_rotation = v.room_rotation;
    out->room_rotation_wins = v.room_rotation_wins;
    out->room_stage_choice = v.room_stage_choice;
    out->room_first_strike = v.room_first_strike;
    out->room_spectators = v.room_spectators;
    out->room_joining = v.room_joining;
    out->rule_special = v.rule_special;
    memcpy(out->room_name, v.room_name, sizeof out->room_name);
    out->room_name[sizeof out->room_name - 1] = 0;
    out->strike = v.strike;
    out->strike_mine = v.strike_mine;
    out->strike_left = v.strike_left;
    out->strike_port = v.strike_port;
    out->strike_stages = v.strike_stages;
    out->strike_cx = v.strike_cx;
    out->strike_cy = v.strike_cy;
    out->playing = v.playing;
    out->owner_port = v.owner_port;
    out->net_map = v.net_map;
    memcpy(out->net_port, v.net_port, sizeof out->net_port);
    out->random_stages = v.random_stages;
    out->room_set_ps = v.room_set_ps;
    out->set_on = v.set_on;
    out->set_bans = v.set_bans;
    out->set_target = v.set_target;
    out->set_step_count = v.set_step_count;
    out->set_played = v.set_played;
    out->set_seat = v.set_seat;
    out->set_prev = v.set_prev;
    out->set_port[0] = v.set_port[0];
    out->set_port[1] = v.set_port[1];
    out->set_wins[0] = v.set_wins[0];
    out->set_wins[1] = v.set_wins[1];
    out->set_game = v.set_game;
    memcpy(out->set_starters, v.set_starters, sizeof out->set_starters);
    memcpy(out->set_stages, v.set_stages, sizeof out->set_stages);
    memcpy(out->set_results, v.set_results, sizeof out->set_results);
    memcpy(out->set_steps, v.set_steps, sizeof out->set_steps);
    out->set_barred = v.set_barred;
    out->room_runback = v.room_runback;
    out->runback_ok = v.runback_ok;
    out->skip_results = v.skip_results;
    out->pick_port = v.pick_port;
    out->pick_mine = v.pick_mine;
    out->forced_stage = v.forced_stage;
    out->watch = v.watch;
    out->set_mask[0] = v.set_mask[0];
    out->set_mask[1] = v.set_mask[1];
    out->set_end_serial = v.set_end_serial;
    out->set_end_mask[0] = v.set_end_mask[0];
    out->set_end_mask[1] = v.set_end_mask[1];
    out->set_end_wins[0] = v.set_end_wins[0];
    out->set_end_wins[1] = v.set_end_wins[1];
    out->set_end_target = v.set_end_target;
    out->set_local_port[0] = v.set_local_port[0];
    out->set_local_port[1] = v.set_local_port[1];
    out->match_port = v.match_port;
    out->menus = v.menus;
    out->spare = v.spare;
    memcpy(out->choose_port, v.choose_port, sizeof out->choose_port);
    memcpy(out->choose_name, v.choose_name, sizeof out->choose_name);
    out->profile_port = v.profile_port;
    out->iron_loser = v.iron_loser;
    out->iron_hidden = v.iron_hidden;
    out->iron_count = v.iron_count;
    out->iron_started = v.iron_started;
    out->iron_end_how = v.iron_end_how;
    out->iron_win = v.iron_win;
    out->iron_lose = v.iron_lose;
    out->iron_forfeit = v.iron_forfeit;
    out->iron_serial = v.iron_serial;
    out->iron_end_serial = v.iron_end_serial;
    out->iron_end_run = v.iron_end_run;
    memcpy(out->iron, v.iron, sizeof out->iron);
    out->iron_keep_stocks = v.iron_keep_stocks;
    out->iron_keep_percent = v.iron_keep_percent;
    out->iron_pick = v.iron_pick;
    out->iron_picking = v.iron_picking;
    out->iron_done = v.iron_done;
    out->iron_mine = v.iron_mine;
    out->iron_known = v.iron_known;
    memcpy(out->iron_picked, v.iron_picked, sizeof out->iron_picked);
    memcpy(out->iron_left_stocks, v.iron_left_stocks, sizeof out->iron_left_stocks);
    memcpy(out->iron_left_percent, v.iron_left_percent, sizeof out->iron_left_percent);
    for (i = 0; i < 4; i++) out->choose_name[i][sizeof out->choose_name[i] - 1] = 0;
    for (i = 0; i < 6; i++) {
        out->port[i].kind = v.port[i].kind;
        out->port[i].character = v.port[i].character;
        out->port[i].costume = v.port[i].costume;
        out->port[i].team = v.port[i].team;
        out->port[i].cpu_level = v.port[i].cpu_level;
        out->port[i].handicap = v.port[i].handicap;
        out->port[i].iron_stocks = v.port[i].iron_stocks;
        out->port[i].iron_percent = v.port[i].iron_percent;
        out->port[i].sync = v.port[i].sync;
        out->port[i].mine = v.port[i].mine;
        out->port[i].busy = v.port[i].busy;
        memcpy(out->port[i].name, v.port[i].name, sizeof out->port[i].name);
        out->port[i].name[sizeof out->port[i].name - 1] = 0;
        memcpy(out->port[i].tag, v.port[i].tag, sizeof out->port[i].tag);
        out->port[i].tag[sizeof out->port[i].tag - 1] = 0;
        out->port[i].ready = v.port[i].ready;
        out->port[i].local = v.port[i].local;
        out->port[i].color_on = v.port[i].color_on;
        out->port[i].color_r = v.port[i].color_r;
        out->port[i].color_g = v.port[i].color_g;
        out->port[i].color_b = v.port[i].color_b;
        memcpy(out->port[i].practice, v.port[i].practice, sizeof out->port[i].practice);
        out->port[i].practice[sizeof out->port[i].practice - 1] = 0;
        memcpy(out->port[i].adjuster, v.port[i].adjuster, sizeof out->port[i].adjuster);
        out->port[i].adjuster[sizeof out->port[i].adjuster - 1] = 0;
        out->port[i].asked = v.port[i].asked;
        out->port[i].asked_character = v.port[i].asked_character;
        out->port[i].asked_costume = v.port[i].asked_costume;
        memcpy(out->port[i].asked_name, v.port[i].asked_name, sizeof out->port[i].asked_name);
        out->port[i].asked_name[sizeof out->port[i].asked_name - 1] = 0;
        out->port[i].wear = v.port[i].wear;
        out->port[i].wear_pick = v.port[i].wear_pick;
        out->port[i].wear_character = v.port[i].wear_character;
        out->port[i].wear_costume = v.port[i].wear_costume;
        memcpy(out->port[i].wear_tag, v.port[i].wear_tag, sizeof out->port[i].wear_tag);
        out->port[i].wear_tag[sizeof out->port[i].wear_tag - 1] = 0;
    }
    return 1;
}

_Static_assert(sizeof(MuIronLine) == sizeof(MuIronRow) && offsetof(MuIronLine, line) == offsetof(MuIronRow, line), "mu_native.h");
_Static_assert(sizeof(MuEventRoomInfo) == sizeof(MuEventRoom), "mu_event_room.h");
_Static_assert(offsetof(MuEventRoomInfo, name) == offsetof(MuEventRoom, name) &&
               offsetof(MuEventRoomInfo, state) == offsetof(MuEventRoom, state) &&
               offsetof(MuEventRoomInfo, place) == offsetof(MuEventRoom, place), "mu_event_room.h");

int mu_event_room(int op, MuEventRoomInfo* io)
{
    MuEventRoom r;
    int answer;
    if (mu_host == NULL || mu_host->version < 64 || mu_host->event_room == NULL) return 0;
    memcpy(&r, io, sizeof r);
    answer = mu_host->event_room(op, &r);
    memcpy(io, &r, sizeof r);
    return answer;
}

_Static_assert(sizeof(MuContestNewsInfo) == sizeof(MuContestNews) && (int) CN_CHAMPION == (int) MU_CONTEST_NEWS_CHAMPION &&
               offsetof(MuContestNewsInfo, character) == offsetof(MuContestNews, character) &&
               offsetof(MuContestNewsInfo, score) == offsetof(MuContestNews, score), "mu_contest_news.h");

void mu_contest_news(const MuContestNewsInfo* news)
{
    MuContestNews n;
    if (mu_host == NULL || mu_host->version < 81 || mu_host->contest_news == NULL) return;
    if (news != NULL) memcpy(&n, news, sizeof n);
    mu_host->contest_news(news != NULL ? &n : NULL);
}

/* ---- the profiles' name tags (docs/lobby-ports-2026-12-23.md) ---- */

enum { TAGS_MAX = 0x78 };   /* the save's name slots */
char* GetNameText(int slot);                    /* mn/mnname.c */
int mu_lobby_tag_save(int slot, const char* tag);   /* shim/mu_lobby_match.c */

static int profile_op(int op, int a, void* io)
{
    if (mu_host == NULL || mu_host->version < 67 || mu_host->lobby_profile == NULL) return 0;
    return mu_host->lobby_profile(op, a, io);
}

int mu_lobby_profile_open(int port)
{
    return profile_op(MU_PROFILE_OPEN, port, NULL);
}

/* The save's names in their order; how many. */
static int tags_read(char out[TAGS_MAX][MU_PROFILE_TAG])
{
    int n;
    memset(out, 0, TAGS_MAX * MU_PROFILE_TAG);
    for (n = 0; n < TAGS_MAX; n++) {
        const char* t = GetNameText(n);
        if (t == NULL) break;
        strncpy(out[n], t, MU_PROFILE_TAG - 1);
    }
    return n;
}

void mu_lobby_tags_frame(void)
{
    static char told[TAGS_MAX][MU_PROFILE_TAG];
    static int told_n = -1;
    static unsigned clock;
    char now[TAGS_MAX][MU_PROFILE_TAG], tag[MU_PROFILE_TAG];
    int n;
    memset(tag, 0, sizeof tag);
    if (profile_op(MU_PROFILE_NEW_TAG, 0, tag) && tag[0] != 0) {
        n = tags_read(now);
        if (n < TAGS_MAX && mu_lobby_tag_save(n, tag)) {
            OSReport("lobby: a name tag from the profile maker saved, %d now\n", n + 1);
        }
    } else if (clock++ % 30 != 0 && told_n >= 0) {
        return;
    }
    n = tags_read(now);
    if (n != told_n || memcmp(now, told, sizeof now) != 0) {
        if (profile_op(MU_PROFILE_TAGS, n, now)) {
            told_n = n;
            memcpy(told, now, sizeof told);
        }
    }
}

int mu_lobby_event_here(void)
{
    return lobby_mode && lobby_event;
}

int mu_lobby_event_left(void)
{
    const int was = event_left;
    event_left = 0;
    return was;
}

int mu_lobby_event_opener(const MuLobbyInfo* room)
{
    int i;
    if (room->owner_port >= 0 && room->owner_port < 4 && room->port[room->owner_port].kind == 1) return room->owner_port;
    for (i = 0; i < 4; i++) {
        if (i < room->ports && room->port[i].kind == 1) return i;
    }
    return 0;
}

static void request(int kind, int port, int a, int b, int c, int d)
{
    MuLobbyRequest r;
    if (mu_host == NULL || mu_host->lobby_request == NULL) return;
    r.kind = kind;
    r.port = port;
    r.a = a;
    r.b = b;
    r.c = c;
    r.d = d;
    mu_host->lobby_request(&r);
}

void mu_lobby_pick(int port, int character, int costume, int team)
{
    OSReport("lobby: pick port %d: character %d costume %d team %d\n", port + 1, character, costume, team);
    request(MU_LOBBY_PICK, port, character, costume, team, 0);
}

void mu_lobby_seat(int port, int action, int cpu_level)
{
    static const char* const names[] = { "take", "leave", "close", "cpu", "tab" };
    OSReport("lobby: seat port %d: %s\n", port + 1, action >= 0 && action < 5 ? names[action] : "?");
    request(MU_LOBBY_SEAT, port, action, cpu_level, 0, 0);
}

void mu_lobby_ready(int port, int on)
{
    OSReport("lobby: port %d %s\n", port + 1, on ? "ready (Start)" : "not ready (B)");
    request(MU_LOBBY_START, port, on ? 1 : 0, 0, 0, 0);
}

void mu_frame_overlay(void)
{
    if (mu_host != NULL && mu_host->version >= 48 && mu_host->frame_overlay != NULL) mu_host->frame_overlay();
}

void mu_lobby_watch(void)
{
    OSReport("lobby: watching the room's match\n");
    request(MU_LOBBY_WATCH, 0, 0, 0, 0, 0);
}

/* The spectate window over the room's select (pressed: with Y; else the room's match can be watched). */
void mu_lobby_spectate(int pressed)
{
    request(MU_LOBBY_WATCH, 0, 4, pressed, 0, 0);
}

void mu_lobby_stage(int stage)
{
    OSReport("lobby: stage %d picked\n", stage);
    request(MU_LOBBY_STAGE, 0, stage, 0, 0, 0);
}

void mu_lobby_stage_back(void)
{
    OSReport("lobby: B on the stage select: back to the character select, not ready\n");
    request(MU_LOBBY_STAGE_BACK, 0, 0, 0, 0, 0);
}

void mu_lobby_teams(int on)
{
    request(MU_LOBBY_TEAMS, 0, on, 0, 0, 0);
}

void mu_lobby_player(int port, int action)
{
    OSReport("lobby: the owner's player window: port %d, %s\n", port + 1, action == 0 ? "kick" : "make leader");
    request(MU_LOBBY_PLAYER, port, action, 0, 0, 0);
}

void mu_lobby_again(void)
{
    OSReport("lobby: another game on the match's connection\n");
    request(MU_LOBBY_AGAIN, 0, mu_contest_online(), 0, 0, 0);   /* (a contest goes on without who left) */
}

void mu_lobby_match_end(int winners, int last, int quit)
{
    OSReport("lobby: match end, winners 0x%x, last 0x%x, quit %d\n", winners, last, quit);
    /* 0x100: the winners are the room's ports (the match kept them); else the network's numbering. 0x200: b is the
     * port of the player who quit, numbered the same way. */
    request(MU_LOBBY_MATCH_END, 0, winners | (mu_lobby_net_kept() ? 0x100 : 0) | (quit >= 0 ? 0x200 : 0),
            quit >= 0 ? quit : 0, last, 0);
}

int mu_lobby_skip_results(void)
{
    MuLobbyInfo info;
    return mu_lobby_info(&info) && info.skip_results;
}

void mu_lobby_set_skip_results(int on)
{
    OSReport("lobby: skip results %d\n", on);
    request(MU_LOBBY_SKIP_RESULTS, 0, on ? 1 : 0, 0, 0, 0);
}

int mu_lobby_runback_ok(void)
{
    MuLobbyInfo info;
    return !mu_lobby_info(&info) || info.runback_ok;
}

void mu_lobby_random_stages(unsigned long long stages)
{
    OSReport("lobby: random stages 0x%08x%08x\n", (unsigned) (stages >> 32), (unsigned) stages);
    request(MU_LOBBY_RANDOM_STAGES, 0, (int) (unsigned) stages, (int) (unsigned) (stages >> 32), 0, 0);
}

int mu_lobby_random_stage(int stage)
{
    MuLobbyView v;
    if (mu_host == NULL || mu_host->lobby_view == NULL || stage < 0 || stage > 63) return -1;
    memset(&v, 0, sizeof v);
    if (!mu_host->lobby_view(&v) || v.random_stages == 0) return -1;
    return (v.random_stages >> stage) & 1 ? 1 : 0;
}

void mu_lobby_rules(int mode, int time, int stocks, int handicap, int damage, int stage_sel)
{
    OSReport("lobby: rules: mode %d time %d stocks %d handicap %d damage %d stage selection %d\n", mode, time, stocks,
             handicap, damage, stage_sel);
    request(MU_LOBBY_RULES, 0, (mode & 0xFF) | (handicap & 0xFF) << 8 | (stage_sel & 0xFF) << 16, time, stocks, damage);
}

void mu_lobby_strike(int stage)
{
    OSReport("lobby: strike %d\n", stage);
    request(MU_LOBBY_STRIKE, 0, stage, 0, 0, 0);
}

void mu_lobby_set_step(int port, int index, int stage0, int stage1, int count)
{
    OSReport("lobby: set step %d (port %d): stages %d %d\n", index, port + 1, stage0, count > 1 ? stage1 : -1);
    request(MU_LOBBY_SET_STEP, port, index, (stage0 & 0xFF) | (stage1 & 0xFF) << 8 | (count & 3) << 16, 0, 0);
}

void mu_lobby_strike_cursor(int x, int y)
{
    request(MU_LOBBY_STRIKE_CURSOR, 0, x, y, 0, 0);   /* each frame: no log */
}

void mu_lobby_game_mode(int special, int teams)
{
    OSReport("lobby: game mode %d, teams %d\n", special, teams);
    request(MU_LOBBY_GAME_MODE, 0, special, teams != 0, 0, 0);
}

void mu_lobby_ironman(int teams, int loser, int hidden, int count, int keep_stocks, int keep_percent, int pick)
{
    OSReport("lobby: Ironman, teams %d, %s advances, lines %s, %d fighters %s, stocks %s, percent %s\n", teams,
             loser ? "loser" : "winner", hidden ? "hidden" : "shown", count, pick ? "picked" : "at random", keep_stocks ? "kept" : "full",
             keep_percent ? "kept" : "reset");
    request(MU_LOBBY_GAME_MODE, 0, 16, teams != 0,
            (loser != 0) | (hidden != 0) << 1 | (keep_stocks != 0) << 2 | (keep_percent != 0) << 3 | (pick != 0) << 4 | count << 8, 0);
}

void mu_lobby_iron_pick(int port, int what, int character)
{
    request(MU_LOBBY_IRON_PICK, port, what, character, 0, 0);
}

void mu_lobby_kept(int port, int stocks, int percent)
{
    OSReport("lobby: port %d is still alive: %d stocks, %d%%\n", port + 1, stocks, percent);
    request(MU_LOBBY_KEPT, port, stocks, percent, 0, 0);
}

void mu_lobby_forfeit(int port)
{
    OSReport("lobby: port %d gives the run up\n", port + 1);
    request(MU_LOBBY_FORFEIT, port, 0, 0, 0, 0);
}

void mu_lobby_text_safe(char* out, const char* in, int size)
{
    int k = 0;
    while (in != NULL && in[k] != 0 && k < size - 1) {
        const char c = in[k];
        const int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' ||
                       c == ',' || c == '"' || c == '\'' || c == '-' || c == '.' || c == ':';
        out[k++] = ok ? c : '-';
    }
    if (size > 0) {
        out[k] = 0;
    }
}

void mu_lobby_name_tag(int port, const char* text)
{
    unsigned char b[16];
    int w[4], k;
    memset(b, 0, sizeof b);
    for (k = 0; text != NULL && k < 16 && text[k] != 0; k++) {
        b[k] = (unsigned char) text[k];
    }
    for (k = 0; k < 4; k++) {
        w[k] = (int) ((unsigned) b[k * 4] | (unsigned) b[k * 4 + 1] << 8 | (unsigned) b[k * 4 + 2] << 16 |
                      (unsigned) b[k * 4 + 3] << 24);
    }
    OSReport("lobby: name tag on port %d (%d bytes)\n", port + 1, text != NULL ? (int) strlen(text) : 0);
    request(MU_LOBBY_NAME_TAG, port, w[0], w[1], w[2], w[3]);
}

void mu_lobby_room_rules(unsigned int packed, int runback)
{
    OSReport("lobby: room rules 0x%08x, runback %d\n", packed, runback);
    request(MU_LOBBY_ROOM_RULES, 0, (int) packed, runback, 0, 0);
}

int mu_lobby_menu_here(void)
{
    return mu_port_rows_enabled();
}

void mu_lobby_open_menu(const char* page)
{
    mu_port_rows_open(page);
}

void mu_lobby_status(int status) { mu_lobby_status_at(status, 0); }

void mu_lobby_status_at(int status, int adjusts)   /* the select sends it on a change only */
{
    request(MU_LOBBY_STATUS, 0, status, adjusts, 0, 0);
}

void mu_lobby_screen(int screen)
{
    if (mu_host != NULL && mu_host->lobby_screen != NULL) mu_host->lobby_screen(screen);
}

int mu_lobby_guest_ports(void)
{
    MuLobbyView v;
    int i, mask = 0;
    if (mu_host == NULL || mu_host->lobby_view == NULL) return 0;
    memset(&v, 0, sizeof v);
    if (!mu_host->lobby_view(&v)) return 0;
    for (i = 0; i < 4; i++) {
        if (v.port[i].local >= 0 && v.port[i].kind == 1) mask |= 1 << i;
    }
    return mask;
}

/* The player colours (docs/lobby-design-2026-12-18.md, "Player colour"): read from the host's view once a frame
 * (VIGetRetraceCount), only while a lobby room's select or match is up. Looks only: nothing here reaches the match's
 * state, so a colour never desyncs. */
static u32 color_retrace = 0xFFFFFFFFu;
static unsigned char color_on[6], color_rgb[6][3], color_teams;

int mu_player_color(int port, unsigned char* r, unsigned char* g, unsigned char* b)
{
    if (port < 0 || port > 5 || (!lobby_mode && !mu_lobby_match_now())) return 0;
    if (VIGetRetraceCount() != color_retrace) {
        MuLobbyView v;
        int i;
        color_retrace = VIGetRetraceCount();
        memset(color_on, 0, sizeof color_on);
        color_teams = 0;
        if (mu_host != NULL && mu_host->lobby_view != NULL) {
            memset(&v, 0, sizeof v);
            if (mu_host->lobby_view(&v)) {
                color_teams = v.teams;
                for (i = 0; i < 6; i++) {
                    color_on[i] = v.port[i].color_on && (v.port[i].kind == 1 || v.port[i].kind == 4);
                    color_rgb[i][0] = v.port[i].color_r;
                    color_rgb[i][1] = v.port[i].color_g;
                    color_rgb[i][2] = v.port[i].color_b;
                }
            }
        }
    }
    if (color_teams || !color_on[port]) return 0;   /* Team Battle keeps the team colours */
    if (!lobby_mode && mu_lobby_match_teams()) return 0;   /* the match's own Team Battle too */
    if (r != NULL) *r = color_rgb[port][0];
    if (g != NULL) *g = color_rgb[port][1];
    if (b != NULL) *b = color_rgb[port][2];
    return 1;
}

void mu_lobby_set_mode(int on)
{
    MuLobbyInfo info;
    if (lobby_mode && !on) {
        event_left = lobby_event;
    }
    lobby_mode = on;
    lobby_event = 0;
    if (on) {
        event_left = 0;
        lobby_event = mu_lobby_info(&info) && info.event >= 0;
    }
}

int mu_lobby_mode(void)
{
    return lobby_mode;
}

int mu_lobby_menu_available(void)
{
    return mu_host != NULL && mu_host->lobby_menu != NULL;
}

int mu_lobby_menu(int op, const char* code, MuLobbyMenuInfo* out)
{
    MuLobbyMenu m;
    int done;
    if (out != NULL) memset(out, 0, sizeof *out);
    if (!mu_lobby_menu_available()) return 0;
    memset(&m, 0, sizeof m);
    done = mu_host->lobby_menu(op, code, &m) != 0;
    if (out != NULL) {
        out->state = m.state;
        out->players = m.players;
        out->in_room = m.in_room;
        out->signed_in = m.signed_in;
        memcpy(out->code, m.code, sizeof out->code);
        out->code[sizeof out->code - 1] = 0;
        memcpy(out->message, m.message, sizeof out->message);
        out->message[sizeof out->message - 1] = 0;
    }
    return done;
}
