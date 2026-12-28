/* The boundary between the game and the machine it runs on.
 *
 * The game is built from the decompiled sources into its own library with its own compiler, so it
 * cannot link against the host directly. Instead the host hands it one table of function pointers
 * (MuHostApi) and takes one back (MuGameApi), both plain C and both versioned. Everything the
 * console's hardware used to do for the game arrives through the first table; everything the host
 * needs to drive the game goes through the second.
 *
 * Shared verbatim by the MSVC host and the GCC game library. No C++, no host types.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_HOST_H
#define MU_HOST_H

#include <stdint.h>
#include "mu_native_pose.h"
#include "mu_lcancel_view.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Our own numbering from 45 (slippi-crt-recomp, 2026-12-18): Melee Unlocked's version 44 without the
 * callbacks of the features we took out (console sessions, Triples, HUD extras, skins, tags, MeleeVS,
 * the Friends room, movement assists, the Redesigned UI, RTX, mod discs, 20XX TE). The game and the
 * host are built together and must match exactly (shim/mu_entry.c). 46: the port's rows in Melee's own
 * Options and Data menus (port_menu_*). 47: the lobby's room on VS mode's character and stage select
 * (lobby_*), and Online > Lobby (lobby_menu). 76: Ironman's kept stocks and percent (MU_LOBBY_KEPT).
 * 78: the voices' language (MU_SOUND_VOICES). 79: Ironman's lines picked by their players (MuLobbyView::iron_pick, MU_LOBBY_IRON_PICK).
 * 80: what a GameCube controller itself sends (MuControllersStatus::sent), for a Phob's settings.
 * 81: how a room's Stadium contest goes, for those who watch (contest_news). */
#define MU_HOST_API_VERSION 81
#define MU_GAME_API_VERSION 11
#define MU_SLIPPI_RESPONSE_CAPACITY 4096u

/* One of the game's plate label pictures (port_menu_label). format 2 is IA4. */
typedef struct MuPlateLabelImage {
    const uint8_t* pixels;
    uint16_t width, height;
    uint32_t format;
} MuPlateLabelImage;

/* A disc file in the game's memory (cosmetics, version 62). data: its data block (HSD_Archive::data), or its first
 * public address (from_root). */
typedef struct MuLoadedFile {
    const char* name;
    void* data;
    int32_t from_root;
    int32_t player, kind, costume;   /* the fighter's player, internal kind and costume (an added one's: its base) */
    int32_t added;                   /* version 63: the added costume they wear, 1 on; 0 a vanilla one */
} MuLoadedFile;

/* MuHostApi::cosmetics_ask (version 63). `added`: a costume the player added, 1 on: costume number vanilla's count +
 * added - 1. `match`: `port` is a player of the match, else a door of the character select. */
enum { MU_COSM_BEGIN = 0,     /* a match begins: whose each port is */
       MU_COSM_SLOTS = 1,     /* the added costumes the port's player has for `character`: a bit each, 1 is bit 0 */
       MU_COSM_BASE = 2,      /* the vanilla costume `added` is made on; -1: not known here */
       MU_COSM_FILE = 3,      /* that costume's whole file, recoloured, to `to` (NULL: only made ready): its size, 0 none */
       MU_COSM_PICTURE = 4,   /* the stock icon (`picture` 0) or portrait (1) that goes with it, RGB5A3 texels to `to`:
                               * 0 the disc's own; 1 the one `key` names; 2 written, `key` its name */
       MU_COSM_EFFECT = 5 };  /* the effect file the fighter of `file` (a costume's) shares with others, with the colours of
                               * the skin on `costume` / `added`, as MU_COSM_FILE gives a costume's; 0: the disc's own serves.
                               * (A host before it answers 0: no version of the interface was needed for it.) */
enum { MU_COSM_STAGE = 8 };   /* 2026-12-27: the whole file to load in the place of the stage's `file` ("GrNLa.dat"), where its skin is made
                               * on a downloaded one (cosmetics::match::stage_copy), to `to` (NULL: only its size); 0: the disc's
                               * own is loaded (a host before it answers so too) */
enum { MU_COSM_TRY = 7 };     /* the style of character select the Cosmetics page's Try it asked for, once: 0 none, 1 Melee's,
                               * 2 Smash 64's */
enum { MU_COSM_MODEL = 6 };   /* 2026-12-27, the select's Smash 64 style (shim/mu_css64.c): `file` names a costume; that file
                               * (`picture` 0) or the fighter's own data's (1), whole, with the skin `port`'s player wears on
                               * `costume` / `added`, to `to` (NULL: only its size). `key`: the fighter's internal kind. No `file`: a number that changes with any skin.
                               * -1: being read in the background, ask again; 0: none (a host before it answers so too) */
typedef struct MuCosmeticsAsk {
    int32_t op, match, port;
    int32_t character;               /* its external id; -1: `file` says whose */
    const char* file;                /* one of the fighter's costume files */
    int32_t costume, added, picture; /* costume: the vanilla one (an added one's base) */
    void* to;
    uint32_t room;
    uint64_t key;
} MuCosmeticsAsk;

/* Values are raw IEEE-754 bits so the two builds can be compared exactly. */
typedef struct MuFighterState {
    uint32_t present, stocks, action, anim_frame;
    uint32_t pos_x, pos_y, pos_z, vel_x, vel_y, vel_z;
    uint32_t percent, facing;
} MuFighterState;

/* scene is GameRouting::curr_state_id (the scene graph's local id, scoped to the current game
 * mode; the existing field). scene_major is GameRouting::curr_mode (::GameModeKind, e.g. GM_VS),
 * added so a script can wait for a specific game mode without also matching its scene ids against
 * a different mode's states. match_frame is VsSceneController::state.frame_count
 * (gm_GetFrameCount()): zero outside a VS-family match, counting from 1 once the match's fighters
 * start simulating, so it lines up native and vanilla traces regardless of how many retraces each
 * build spent booting or sitting in menus to get there. */
typedef struct MuStatePod {
    uint32_t rng, scene;
    MuFighterState player[6];
    uint32_t scene_major, match_frame;
    /* Canonical main/rules menu navigation, without pointers or padding. */
    uint32_t menu_kind, menu_previous, menu_selection, menu_entering;
} MuStatePod;

/* The console's 40.5 MHz timebase, which the host advances deterministically. */
#define MU_TB_HZ 40500000ull

/* Why the game stopped. */
enum { MU_STOP_EXIT = 0, MU_STOP_RESET = 1, MU_STOP_PANIC = 2 };

/* One controller, laid out as the game's PADStatus is. */
typedef struct MuPadStatus {
    uint16_t button;
    int8_t stick_x, stick_y, sub_x, sub_y;
    uint8_t trigger_l, trigger_r, analog_a, analog_b;
    int8_t err;
} MuPadStatus;

/* Version 47 (ours). The YouGame lobby's room as VS mode's select shows it (docs/lobby-design-2026-12-18.md).
 * The host holds the lobby (runtime/online/lobby_service.h); the game draws the room's ports on the select's
 * doors and sends what the player does there back as requests. */
typedef struct MuLobbyPort {
    int8_t kind;        /* 0 closed, 1 human, 2 CPU, 3 Phillip, 4 a player sitting out on it (their port kept) */
    int8_t character;   /* external id 0-25; -1 none; -2 random */
    uint8_t costume;
    uint8_t team;       /* 0 red, 1 blue, 2 green */
    uint8_t cpu_level;  /* CPU: 1-9 */
    uint8_t handicap;
    uint8_t mine;       /* this game's player holds it (their port, or their Phillip) */
    uint8_t busy;       /* its player's status: 0 free, 1 rules screen, 2 our settings, 3 loading, 4 in a match, 5 away,
                           6 Room Rules, 7 Game mode, 8 name tag list, 9 Phillip's page; 11 still on the match's
                           results while others are back on the select; 12 in the room's match (its stage select
                           too); 13 waiting for the room's set to end (the port shown sitting out, kind 4);
                           17 (version 67) in the profile maker */
    char name[24];      /* human, sitting out, or the player's own CPU: the player's tag (ASCII); else empty */
    char tag[20];       /* human: the name tag they chose on the select (the game's text bytes); empty: none */
    uint8_t ready;      /* human: ready (Start on the select); every playing human ready takes the room on */
    int8_t local;       /* a player of this PC holds it: 0 its own player, 2-4 a guest (its controller's pads come on
                           this port); -1 another PC's */
    uint8_t color_on;   /* the holder's player colour (lobby matches): shield, door, name tag, hand, emblem */
    uint8_t color_r, color_g, color_b;
    uint8_t asked;      /* version 64: a free port of an event's room somebody was asked to: 1 waiting, 2 they said no */
    int8_t asked_character;   /* theirs, -1 none */
    uint8_t asked_costume;
    char asked_name[24];
    char practice[33];  /* version 58: human or sitting out, away in solo practice: the event ("Training Lab"); else empty */
    char adjuster[24];  /* version 65: a CPU: another player who has its CPU TYPE window open; else empty */
    /* Version 67: a player of this PC's profile goes on their port (docs/lobby-ports-2026-12-23.md). wear goes up each
     * time it does (0: never); wear_pick: the character and costume too (-1: their pick stays); wear_tag: their preferred
     * name tag, the save's text bytes, empty for none. */
    uint8_t wear, wear_pick;
    int8_t wear_character;
    uint8_t wear_costume;
    char wear_tag[20];
    /* Version 76, Ironman, phase 2: the stocks (0: the rules') and the percent the port starts the match with. */
    uint8_t iron_stocks;
    uint16_t iron_percent;
    /* Version 77, File sync (docs/room-file-sync-2026-12-22.md): a human's game is still receiving the room's files:
     * 1 + the percent it has (1-100); 0: it has them all, or nothing is synced. The select's SYNC bar under the tag. */
    uint8_t sync;
} MuLobbyPort;

/* Version 70: a port's line of fighters in game mode Ironman (docs/ironman-mode-2026-12-24.md). */
#define MU_IRON_LINE 25
typedef struct MuIronRow {
    uint8_t on;         /* the port is in the run; 0: nobody plays on it, or it waits for the next run */
    uint8_t out, quit;  /* out of it: out of fighters, or gave it up (quit) */
    uint8_t count, at;  /* the fighters in the line, and the one whose turn it is (count: played through) */
    int8_t line[MU_IRON_LINE];   /* external ids; -1: not shown yet */
} MuIronRow;

typedef struct MuLobbyView {
    int32_t event;         /* version 64: the Training CE event the room plays (page * 100 + number); -1: VS mode's room */
    uint32_t rev;          /* the lobby state's revision (low 32 bits) */
    int8_t local_port;     /* the port this game's player holds; -1 sitting out */
    int8_t hand_port;      /* the port whose hand the player moves: local_port, or a closed one to take */
    uint8_t ports;         /* the room's ports (2-6; the select shows 4) */
    uint8_t phase;         /* 0 character select, 1 stage select, 2 match */
    uint8_t teams;         /* Team Battle */
    uint8_t can_start;     /* the owner would take Start now (blocker empty) */
    uint8_t net;           /* phase 2, the match's connection: 0 none (played on this PC alone), 1 finding the
                              players' addresses, 2 handed to the netplay (read its match state), 3 failed */
    int8_t own_port;       /* the player's port in any form (playing, their own CPU, sitting out); -1 none */
    int32_t stage;         /* phase 2: the stage (the id the stage select hands Slippi's selections) */
    uint32_t seed;         /* phase 2: the match's seed */
    MuLobbyPort port[6];   /* phase 2: the frozen setup's seats (random characters drawn); else the room's */
    char blocker[64];      /* why Start can't be pressed; empty when it can */
    char match_id[64];     /* phase 2 */
    /* The room's rules, as Melee's Custom Rules screen holds them (GameRules): mode 0 Time, 1 Stock, 2 Coin,
     * 3 Bonus; time in minutes (0 none; with Stock, the stock time limit); handicap 0 Off, 1 Auto, 2 On; damage
     * ratio in tenths (5-20); stage selection (StageSelectMode, 0-4). may_edit: this player may change them. */
    uint8_t rule_mode, rule_time, rule_stocks, rule_handicap, rule_damage, rule_stage_sel, may_edit, is_owner;
    /* Room Rules (the room's own rows): ports (2-4 on the select), who edits the rules and who closes ports (0 Owner,
     * 1 Anyone), set (0 Off, 1 Bo3, 2 Bo5, 3 Ft3, 4 Ft5, 5 Ft10), who plays next (0 Winner stays, 1 Winner leaves,
     * 2 Leaves after rotation_wins wins, 3 Owner stays), stage choice (0 Pick, 1 Strike), first strike (0 Random,
     * 1 Loser, 2 Winner), spectators and joining (0/1), set stages (0 Slippi's: FD a starter, Stadium a counterpick;
     * 1 Stadium a starter, FD a counterpick). is_owner: this player owns the room. */
    uint8_t room_ports, room_editors, room_ports_by, room_set, room_rotation, room_rotation_wins, room_stage_choice,
        room_first_strike, room_spectators, room_joining, rule_special, room_set_ps;
    /* rule_special: the room's game mode, the Game mode window's list (lobby_state Special): 0 Melee, 1 Stamina,
     * 2 Super Sudden Death, 3 Giant, 4 Tiny, 5 Invisible, 6 Single-Button, 7 Lightning, 8 Slo-Mo, 9 Fixed-Camera,
     * 10 War, 11 Tennis, 12 Tag, 13 Turbo, 14 Volleyball, 15 Stadium, 16 Ironman,
     * 17 Smashketball, 18 Soccer (these two: rule_mode is 1 and rule_stocks the goals to win),
     * 19 King of the Hill (the same, with the seconds to hold it), 20 Random Knockback, 21 Hazard. */
    char room_name[32];   /* the room's name (lobby_state kNameMax 24 bytes), ended by 0 */
    /* Striking (phase 1, Room Rules' Stage choice: Strike): strike_stages has a bit per stage still in (Slippi's stage
     * id, the select's stkind); strike_mine: this player's side strikes now, strike_left times; strike_port: a port on
     * the striking side (-1: none). strike 0: the room picks (the first pick wins). strike_cx, strike_cy: the
     * striker's cursor (the shared cursor) in thousandths of the stage select's units, for the others; -32768: none. */
    uint8_t strike, strike_mine, strike_left;
    int8_t strike_port;
    int16_t strike_cx, strike_cy;
    uint64_t strike_stages;
    /* playing: the room's match (phase 1 or 2) holds this player; the select follows the room only then. Everyone
     * else stays on the select (sitting out, joined during it, back from it). */
    uint8_t playing;
    int8_t owner_port;   /* the room owner's port (the crown under their tag on the select); -1: none */
    /* A connected lobby match (net 2): each netplay player index's room port, so the players keep their ports in the
     * match (Slippi's netplay numbers them 0..n-1); then the free ports for the unused indices. net_map 0: none. */
    uint8_t net_map;
    int8_t net_port[4];
    /* The room's Random Stage Select list: a bit per stage id (as stage; bit n = stage n), every game's Random picks from
     * it; 0: every stage (vanilla's default). */
    uint64_t random_stages;
    /* A set under way (Room Rules' Set row; lobby_state SetPlay): its game setup is Slippi's ranked screen.
     * set_on: the room has one; set_seat: this player's seat in it (0 strikes first in game 1; -1: not a player);
     * set_port: each seat's room port; set_game: the game being set up or played (1-based); set_wins; set_prev: the seat
     * that won the last game (-1 in game 1); set_bans: the winner's bans after game 1; set_target: games to take it;
     * set_starters: game 1's five stages, set_stages: the later games' six (stage ids, Slippi's screen order);
     * set_results: each game's winning seat (set_played of them); set_steps: this game's steps taken (set_step_count of
     * them), Slippi's 5-byte step packets {step, 0, 0, stage, stage}; set_barred: DSR, a bit per stage the loser may not
     * take (bit n = stage n). */
    uint8_t set_on, set_bans, set_target, set_step_count, set_played;
    int8_t set_seat, set_prev;
    int8_t set_port[2];
    uint8_t set_wins[2];
    uint16_t set_game;
    uint8_t set_starters[5], set_stages[6];
    uint8_t set_results[19];
    uint8_t set_steps[5][5];
    uint64_t set_barred;
    /* Room Rules' Salty runback (0 off in sets, 1 on, 2 off) and whether it is allowed now (off in a set by default). */
    uint8_t room_runback, runback_ok;
    /* Additional Rules' Skip results: the room's match goes straight back to the character select (the match's, as the
     * room froze it, while one is played). */
    uint8_t skip_results;
    /* Stage Selection on the room's stage select: the port whose player picks (Turns, Loser's pick; -1 anyone), 1 when
     * it is this player, and the stage the room chose (Random, Ordered; the select's stkind, -1 none). The picker's
     * cursor comes in strike_cx/strike_cy. rule_stage_sel 5: Strike. */
    int8_t pick_port;
    uint8_t pick_mine;
    int16_t forced_stage;
    /* 1: the room's match can be watched now (this player doesn't play it; its stream's newest game has come, far
     * enough ahead); the select leaves for it with MU_LOBBY_WATCH. 2: no longer sent. 3: the spectate window over the
     * lobby's page was closed: the select goes back to that page, as B does. 4: the match can be watched and no window is
     * open: the select asks for the spectate window over itself (MU_LOBBY_WATCH a = 4). */
    uint8_t watch;
    /* Sets on the select (docs/lobby-design-2026-12-18.md, "Built: set counters, lights and confetti"): set_mask, each
     * side's room ports while a set is under way (a bit per port; a team's every member). The room's last set's end:
     * set_end_serial counts its ended sets (the select plays each once), set_end_mask the winning and the losing side's
     * ports (0 once the next match starts), set_end_wins their games (the winner's first), set_end_target the set's. */
    uint8_t set_mask[2];
    uint16_t set_end_serial;
    uint8_t set_end_mask[2];
    uint8_t set_end_wins[2];
    uint8_t set_end_target;
    /* Each set seat's room port played on this PC (this player's or a guest's on another controller); -1 none. Both
     * when the two on one PC play each other: the set's screen takes each seat's steps from its own controller. */
    int8_t set_local_port[2];
    /* Phase 2: the port of this PC's first human in the match, whose controller the netplay reads as its own (a
     * guest's when this game's player sits out or holds a later port); -1: nobody here plays it. */
    int8_t match_port;
    uint8_t menus;      /* version 65: somebody else in the room is in the rules, the game mode or a CPU's window: nobody
                           can ready, nothing starts */
    /* Version 67. spare: this PC's controllers plugged in that nobody plays with (START on one takes a free port, so the
     * free ports say PRESS START); choose_port: by controller, the free port each is choosing (-1: none), and
     * their names. profile_port: the port of the player of this PC whose profile window is up over the select; -1 none. */
    uint8_t spare;
    int8_t choose_port[4];
    char choose_name[4][24];
    int8_t profile_port;
    /* Version 70, game mode Ironman (rule_special 16): its settings; the run (iron_serial counts them; iron_started: a match
     * of it counted, or somebody gave up); the last run's end: iron_end_serial counts them, iron_end_run the run it ended,
     * iron_end_how 0 a line played through, 1 the others out of fighters, 2 somebody gave up, iron_win and iron_lose a bit
     * per port. iron_forfeit: a bit per port whose player, on this PC, may give the run up. */
    uint8_t iron_loser, iron_hidden, iron_count;
    uint8_t iron_started, iron_end_how, iron_win, iron_lose, iron_forfeit;
    uint16_t iron_serial, iron_end_serial, iron_end_run;
    MuIronRow iron[6];
    uint8_t iron_keep_stocks, iron_keep_percent;   /* version 76: who is alive at a match's end keeps theirs */
    /* Version 79. iron_pick: the setting, everyone picks their own line; iron_picking: they are being picked now: a row's `line`
     * then has the fighters this PC may see (its own players' and their teammates'), iron_picked how many each port has,
     * iron_done a bit per port that confirmed theirs, iron_mine the ports whose players pick on this PC. iron_known: the ports
     * whose whole line this PC saw picked: shown with hidden lines too. iron_left_*: what a port starts its next match with,
     * when that isn't afresh (0, 0). */
    uint8_t iron_pick, iron_picking, iron_done, iron_mine, iron_known;
    uint8_t iron_picked[6];
    uint8_t iron_left_stocks[6];
    uint16_t iron_left_percent[6];
} MuLobbyView;

enum {
    MU_LOBBY_PICK = 1,      /* port, a char, b costume, c team, d handicap */
    MU_LOBBY_SEAT = 2,      /* port, a action (MU_LOBBY_SEAT_*), b CPU level */
    MU_LOBBY_START = 3,       /* a: 1 Start on the select (this player's port ready), 0 B (not ready) */
    MU_LOBBY_STAGE = 4,     /* a stage (the stage select's id, as MuLobbyView::stage), or -1 for a random one */
    MU_LOBBY_TEAMS = 5,     /* a: Team Battle on */
    MU_LOBBY_MATCH_END = 6, /* the view's match_id; a: the winning ports, one bit each (0: not known); 0x100: they are
                               room ports; bit 0x200: b is the port of the player who quit (L+R+A+Start);
                               c (version 70): the ports in last place, as the winners */
    MU_LOBBY_STATUS = 7,    /* a: the player's status (MuLobbyPort::busy's numbers); b (version 65): 1 + the port whose CPU
                               TYPE window (a 17: whose profile) they have open, 0 none */
    MU_LOBBY_RULES = 8,     /* the rules screen's: a mode | handicap << 8 | stage selection << 16, b time, c stocks,
                               d damage ratio (tenths); as MuLobbyView's rule_* */
    MU_LOBBY_ROOM_RULES = 9, /* Room Rules: a ports | editors << 4 | ports by << 5 | set << 8 | who plays next << 12 |
                               wins << 16 | stage choice << 20 | first strike << 24 | spectators << 28 | joining << 29 |
                               set stages << 30; b Salty runback (0 off in sets, 1 on, 2 off);
                               as MuLobbyView's room_* */
    MU_LOBBY_STRIKE = 10,   /* the striking side hides a stage: a its stage id */
    MU_LOBBY_STRIKE_CURSOR = 11, /* the striker's cursor on the stage select: a x, b y (thousandths), each frame */
    MU_LOBBY_GAME_MODE = 12, /* the select's Game mode window: a the game mode (MuLobbyView::rule_special), b Team Battle;
                                c (version 70), Ironman's settings: bit 0 the loser goes on, bit 1 hidden lines, bits 2 and 3
                                (version 76) stocks and percent are kept, bit 4 (version 79)
                                everyone picks their own line, bits 8-15
                                the fighters in a line (0: the settings stay) */
    MU_LOBBY_NAME_TAG = 13,  /* the name tag the player chose on port `port`: its text's bytes in a, b, c, d (16 bytes,
                                zero-padded, little-endian words); all zero: none */
    MU_LOBBY_PLAYER = 15,    /* the room's owner, another player's name box on port `port`: a 0 kick them out of the
                                room, 1 make them the room's leader */
    MU_LOBBY_STAGE_BACK = 16, /* B on the room's stage select: everyone back to the character select */
    MU_LOBBY_RANDOM_STAGES = 17, /* the rules screen's Random Stage Select: a, b the low and high words of
                                    MuLobbyView::random_stages */
    MU_LOBBY_SET_STEP = 18,  /* a set's game setup, this player's step: a its number (Slippi's), b its stages: stage |
                                stage << 8 | count << 16 */
    MU_LOBBY_SKIP_RESULTS = 19, /* Additional Rules' Skip results: a 1 on, 0 off */
    MU_LOBBY_WATCH = 20,     /* the select leaves to watch the room's match (MuLobbyView::watch): the replay player
                                takes the match's stream (replay_start answers until the watched game's scene ends);
                                a = 2, 3: no longer sent; a = 4: the
                                spectate window over the select, b 1 when Y was pressed */
    MU_LOBBY_KEPT = 22,      /* version 76, Ironman, before MATCH_END: port `port` (numbered as its winners) is still alive,
                                a its stocks left, b its percent */
    MU_LOBBY_IRON_PICK = 23, /* version 79, Ironman: the line of the player on port `port`, of this PC, while they are picked:
                                a 1 add the fighter b, 2 take the confirmation or the last one back, 3 the rest at random,
                                4 confirm it */
    MU_LOBBY_FORFEIT = 21,   /* version 70, Ironman: the player on port `port`, of this PC, gives the run up */
    MU_LOBBY_AGAIN = 14      /* a tie in a lobby match: play Sudden Death on the same connection (the host sends the
                                match's selections again; the game waits for the match state to say ready) */
};
enum { MU_LOBBY_SEAT_TAKE = 0, MU_LOBBY_SEAT_LEAVE = 1, MU_LOBBY_SEAT_CLOSE = 2, MU_LOBBY_SEAT_CPU = 3,
       MU_LOBBY_SEAT_TAB = 4, /* the player's own port: playing to sitting out, else to playing (the game sends 0 and 1) */
       MU_LOBBY_SEAT_STANDBY = 5 /* another player still on the match's results: their port to stand by (sits out) */,
       MU_LOBBY_SEAT_GUEST_OUT = 6 /* a guest of this PC, by B with the coin in hand: out of the room (version 67) */ };
enum { MU_LOBBY_SCREEN_NONE = 0, MU_LOBBY_SCREEN_CSS = 1, MU_LOBBY_SCREEN_SSS = 2, MU_LOBBY_SCREEN_MATCH = 3 };

typedef struct MuLobbyRequest {
    int32_t kind;
    int32_t port;
    int32_t a, b, c, d;
} MuLobbyRequest;

/* The lobby as Online > Lobby shows it (lobby_menu). */
typedef struct MuLobbyMenu {
    uint8_t state;        /* MU_LOBBY_MENU_STATE_* */
    uint8_t players;      /* OPEN: the lobby's players */
    uint8_t in_room;      /* OPEN: this player is in a room (Enter room goes to VS mode's select) */
    uint8_t signed_in;    /* signed in to YouGame (a lobby needs it) */
    char code[8];         /* OPENING, OPEN: the lobby code (6 letters and digits) */
    char message[96];     /* STOPPED: why; NONE: why a lobby can't be opened, if it can't */
} MuLobbyMenu;
enum { MU_LOBBY_MENU_STATE_NONE = 0, MU_LOBBY_MENU_STATE_OPENING = 1, MU_LOBBY_MENU_STATE_OPEN = 2,
       MU_LOBBY_MENU_STATE_STOPPED = 3 };
enum { MU_LOBBY_MENU_STATUS = 0, MU_LOBBY_MENU_CREATE = 1, MU_LOBBY_MENU_JOIN = 2, MU_LOBBY_MENU_LEAVE = 3,
       /* the lobby's screen (the in-game menu's "lobby" page) sent the player into their room: nonzero once,
        * and the online menu goes to VS mode's select */
       MU_LOBBY_MENU_GO = 4,
       /* the player backed out of their room's select (B): they leave the room, and the online menu
        * opens the lobby's screen again; zero when the player was in no lobby room */
       MU_LOBBY_MENU_BACK = 5 };

typedef void (*MuDiscDone)(int32_t result, void* user);
typedef void (*MuCardDone)(int32_t result, void* user);

/* What a scripted run wants a VS match to be, so the sweep does not have to
 * drive the character and stage screens by cursor position for every
 * combination. The menus still run; only the result is forced. */
typedef struct MuMatchPlayer {
    int32_t kind;        /* CharacterKind, or negative for an empty slot */
    int32_t cpu;         /* 0 human, 1 CPU */
    int32_t cpu_level;   /* 1..9, ignored for a human */
    int32_t costume;
} MuMatchPlayer;

typedef struct MuMatchOverride {
    int32_t stage;       /* the rules' stage kind */
    MuMatchPlayer players[6];
} MuMatchOverride;

/* Version 9: Slippi replay playback (--replay). The host parses the .slp and answers what Slippi's
 * playback codes ask Dolphin for over EXI (game info, frame data, stock steal); the game applies it
 * at the sites those codes patch and hands back Slippi pre-frame and post-frame payloads, which the
 * host writes as a new .slp. */
typedef struct MuReplayStart {
    uint8_t game_info[0x138];   /* the Game Start event's game info block: big-endian, console layout */
    uint32_t random_seed;       /* the game's seed at match start */
    uint32_t codes;             /* MU_REPLAY_CODE_*: the gameplay codes in the replay's code list */
    uint8_t is_pal, preload_ps, frozen_ps, resync;
    uint8_t ps_frozen_toggle;   /* the data byte of the replay's IngameCheckIfFrozen code */
    uint8_t flags;              /* MU_REPLAY_START_NAMES: names below are filled (older hosts leave 0) */
    uint8_t reserved[2];
    char names[4][32];          /* each port's name over its fighter (Shift JIS, NUL ended): the display name, else the
                                   connect code, as Slippi's player shows them; empty with Hide player names in replays */
} MuReplayStart;
#define MU_REPLAY_START_NAMES 0x01u

/* One character's record in a fetched frame (Dolphin's prepareCharacterFrameData). */
typedef struct MuReplayCharacter {
    uint32_t present;
    uint32_t random_seed;
    float joystick_x, joystick_y, cstick_x, cstick_y, trigger;
    uint32_t buttons;           /* processed buttons, as the game held them */
    float x, y, facing;
    uint32_t action_state;
    float percent;              /* NaN bits 0xFFFFFFFF when the replay has none */
    uint8_t joystick_x_raw, joystick_y_raw, cstick_x_raw, cstick_y_raw;
} MuReplayCharacter;

enum { MU_REPLAY_WAIT = 0, MU_REPLAY_CONTINUE = 1, MU_REPLAY_TERMINATE = 2 };

typedef struct MuReplayFrame {
    int32_t result;             /* MU_REPLAY_* */
    uint32_t seed_exists, seed; /* the frame's starting seed (Frame Start event) */
    MuReplayCharacter character[4][2];   /* [port][0 leader, 1 follower] */
    uint32_t live_ports;        /* bit per port the player controls (replay takeover): its recorded
                                   inputs are not applied, the controller's are */
} MuReplayFrame;

/* Gameplay codes a replay's list can carry (the Dolphin-denylisted list, by injection address). */
#define MU_REPLAY_CODE_UCF084            0x00000001u
#define MU_REPLAY_CODE_NEUTRAL_SPAWN     0x00000002u
#define MU_REPLAY_CODE_FREEZE_GLITCH     0x00000004u
#define MU_REPLAY_CODE_INIT_STAGE_DATA   0x00000008u
#define MU_REPLAY_CODE_INIT_PLAYER_DATA  0x00000010u
#define MU_REPLAY_CODE_OFFSCREEN_DAMAGE  0x00000020u
#define MU_REPLAY_CODE_DEAD_UP_FALL      0x00000040u
#define MU_REPLAY_CODE_FD_BG_SEED        0x00000080u
#define MU_REPLAY_CODE_PS_ZERO_BUFFER    0x00000100u
#define MU_REPLAY_CODE_PS_IS_VALID       0x00000200u
#define MU_REPLAY_CODE_PS_FROZEN_CHECK   0x00000400u
#define MU_REPLAY_CODE_PS_FILE_LOAD      0x00000800u
#define MU_REPLAY_CODE_WHISPY_FIX        0x00001000u
#define MU_REPLAY_CODE_NANA_DETERMINISM  0x00002000u
#define MU_REPLAY_CODE_PS_MONITOR        0x00004000u
#define MU_REPLAY_CODE_PREVENT_WOBBLING  0x00008000u
#define MU_REPLAY_CODE_UCF_OTHER         0x00010000u   /* a UCF version other than 0.84 or 0.8 */
#define MU_REPLAY_CODE_UCF08             0x00020000u   /* UCF 0.8: dashback, shield drop, tumble (Slippi before 0.84) */
#define MU_REPLAY_CODE_PS_PRELOAD        0x00040000u   /* 2023 Preload Stadium Transformations: the next one rolled early */
#define MU_REPLAY_CODE_CASTLE_WIND_RESET 0x00080000u   /* Slippi 3.7.0: Peach's Castle wind starts every game the same */
#define MU_REPLAY_CODE_KONGO_LOG_RESET   0x00100000u   /* Slippi 3.7.0: Kongo Jungle's log bridge starts every game the same */

/* Version 13, test harness only (--online-test): an online match the game enters without its
 * menus, the way replay playback does. */
typedef struct MuOnlineMatch {
    uint8_t game_info[0x138];   /* the Game Start event's game info block: big-endian, console layout */
    uint32_t random_seed;       /* the game's seed at match start */
    uint8_t local_port;         /* 0-3: the controller port the local player's pad is read from */
    uint8_t delay_frames;       /* local input delay */
    uint8_t mode;               /* Slippi mode id: 0 Ranked, 1 Unranked, 2 Direct, 3 Teams, 4 Party */
    uint8_t reserved;
} MuOnlineMatch;

/* Native-only HSD_PObj scope event used by the optional render-stream audit. */
typedef struct MuNativeRenderScopeEvent {
    uint32_t sequence;
    uint32_t scope_id;
    uint32_t phase; /* 1: begin PObj; 2: end PObj */
    uint32_t reserved;
} MuNativeRenderScopeEvent;

/* A lobby's players in a Training CE event (MuHostApi::event_room, version 64). */
/* page -1 (version 67): the VS mode room the player is in; its ports are asked for as an event's are. */
enum { MU_EVENT_ROOM_OPEN = 0,     /* each frame of an event's select: 1 when a lobby is open; row: how many can be asked */
       MU_EVENT_ROOM_LIST = 1,     /* the invite window opens, and each frame it is: how many rows; name: the room this PC's
                                    * player leaves by asking (they are in another), else empty */
       MU_EVENT_ROOM_ROW = 2,      /* one of them, `row`: name, place (where they are), character, costume, color, state */
       MU_EVENT_ROOM_ASK = 3,      /* row, to port; ports: the other free ports a group may take. The room is made with it
                                    * when there is none yet: page, event, opener (this PC's port) and the CPUs there */
       MU_EVENT_ROOM_UNASK = 4,    /* port */
       MU_EVENT_ROOM_NEWS = 5,     /* a player of the match changed the event's menu: name, place (what, two lines) */
       MU_EVENT_ROOM_PLAY = 6,     /* each frame of a room's event; state 1: its pads are still held at the start (Syncing) */
       MU_EVENT_ROOM_OVER = 7 };   /* it is left */
typedef struct MuEventRoom {
    int32_t page, event, opener, port, row;
    uint32_t ports;             /* a bit per port */
    int8_t cpu_level[4];        /* 0: no CPU on the port */
    int8_t cpu_character[4];    /* -1 none yet */
    uint8_t cpu_costume[4];
    int32_t character, costume;
    int32_t color;              /* 0xRRGGBB, -1 none */
    int32_t state;              /* 0 can be asked, 1 asked, 2 in the event already */
    char name[25];
    char place[67];
} MuEventRoom;

/* How a lobby room's Stadium contest goes, for the players who wait and watch (MuHostApi::contest_news, version 81). */
enum { MU_CONTEST_NEWS_SETUP = 0,     /* the host is at the settings */
       MU_CONTEST_NEWS_FIGHTER = 1,   /* one fighter for everyone is being chosen */
       MU_CONTEST_NEWS_VOTE = 2, MU_CONTEST_NEWS_DRAW = 3,   /* the next event: voted on, or drawn */
       MU_CONTEST_NEWS_TURN = 4,      /* `who`'s turn at the event, on or about to be */
       MU_CONTEST_NEWS_MATCH = 5,     /* everyone's match */
       MU_CONTEST_NEWS_SCORES = 6,    /* the event is over: what each made of it */
       MU_CONTEST_NEWS_CHAMPION = 7 };/* the contest is: `who` won it, -1 nobody */
typedef struct MuContestNews {
    int32_t state, who;
    int32_t round, rounds;            /* the event's number, and how many; past them it is a deciding one */
    int32_t tries, vote;              /* the settings: tries at an event, events voted on or drawn */
    int32_t points[4];                /* by the room's ports */
    int8_t character[4];              /* external ids; -1: nobody there */
    uint8_t costume[4];
    char event[32];                   /* TURN to SCORES: its name */
    char score[4][24];                /* and what each has made of it so far, as the contest writes it; empty: nothing yet */
} MuContestNews;

/* Solo practice (MuHostApi::practice). Characters are external ids. */
typedef struct MuPractice {
    int32_t page, event;                  /* TM-CE's event; event -1: its event select */
    int32_t character, costume;           /* -1: picked on the event's character select */
    int32_t opponent, opponent_costume;   /* -1: picked there; -2: the event has none, or its own */
    int32_t port;                         /* the player's controller, 0-3; POLL: 1, a fighter is behind the window; HINT: 1, Y spectates */
    int32_t scene;                        /* POLL: 0 character select, 1 match, 2 stage select, -1 event select */
} MuPractice;

/* One player of a match about to be built (MuHostApi::match_start): the setup's own values. */
typedef struct MuMatchSlot {
    int8_t character;                     /* CharacterKind */
    uint8_t type;                         /* 0 a player, 1 a CPU, 3 empty */
    uint8_t controller;                   /* the port it reads + 1; 0 its slot's own */
    uint8_t reserved;
} MuMatchSlot;

/* MuHostApi::results (version 54). */
typedef struct MuResults {
    int32_t play;
    float x0, y0, x1, y1, alpha;
    int32_t by, who;   /* ports: who KO'd whom, or whose combo on whom */
    int32_t ko;        /* the match's frame, 0 at GO */
    float bright;      /* the picture's: 0 black, 1 as it is */
    /* Version 59: the big window's tabs. In: `big`, the window is open; `held`, what the controllers hold together (PAD's
     * bits, MU_RESULTS_LEFT and on for the sticks); `stay`, the game can't go to Training CE from here (online, a
     * tournament); how far the timeline's and the replay manager's insides have come, 0 to 1; and the picture of the
     * player cards' frame (guest memory, a GX format without a palette). */
    int32_t big, stay;
    uint32_t held;
    float timeline, page;
    const void* card;
    int32_t card_width, card_height, card_format;
    /* Out (tab: in, the last answer): the tab (0 the highlights, 1 the timeline, 2 the replay manager), MU_RESULTS_PLAYING and on. */
    int32_t tab;
    uint32_t flags;
    /* Version 68, out: a combo that took no stock: its hits and damage. 0 hits: a KO. */
    int32_t hits, damage;
} MuResults;

/* MuHostApi::event_clip (version 73). */
typedef struct MuEventClip {
    const char* name;                       /* app/source/event_clips' */
    int32_t frame;                          /* from 0; past its end: its last */
    float x0, y0, x1, y1, bright;           /* in the picture's 640 by 480; bright 0: not shown */
    /* Out. */
    int32_t length;                         /* its frames */
    uint32_t buttons;                       /* PAD's bits */
    float stick[2], c[2];                   /* -1 to 1 */
} MuEventClip;

/* MuHostApi::match_stats (version 57): one player's, all 0 for a port nobody played. */
typedef struct MuMatchStats {
    int32_t kills, openings, conversions;   /* conversions: the openings with more than one hit */
    float damage;
    int32_t neutral_wins, counter_hits, good_trades;
    int32_t rolls, air_dodges, spot_dodges, wavedashes, wavelands, dash_dances, ledge_grabs;
    float inputs, digital;                  /* a minute */
    int32_t l_cancels, l_cancels_missed;
} MuMatchStats;

/* Version 55: a part of a replay for the Lab (lab_part). */
typedef struct MuLabPart {
    int32_t start, end;                   /* the replay's frames: the player takes over at start */
    int32_t still;                        /* the opponent stands still in place of repeating the match */
    int32_t stage;
    int32_t character, costume;           /* the player's */
    int32_t opponent, opponent_costume;
    int32_t port;                         /* the controller, 0-3 */
    int32_t entry;                        /* its file on the disc */
    int32_t match_port[2];                /* the ports the player and the opponent had in the match, 0-3 */
} MuLabPart;

/* Phillip on the character select (MuHostApi::phillip, version 56). An AI is a number the host gives it, the same as
 * long as the program runs: 0 none (Melee's CPU), 1 Auto, 2 and up one AI, MU_PHILLIP_PRESET_ID and up the other presets
 * (version 60), whose AI follows the match. Characters are CharacterKind. */
typedef struct MuPhillipState {
    uint32_t serial;       /* what the game last read; the host's when it answers 1 */
    uint32_t plays;        /* the fighters a downloaded AI plays, a bit a character */
    int32_t ai[4];         /* who plays a CPU on each port */
    char like[4][24];      /* and the player he plays like; empty: the AI's own default */
    char date[16];         /* when the server's list was fetched; empty: there is none */
    int32_t here, server;  /* AIs downloaded, and in the list */
    int8_t refresh;        /* 1 the list is being fetched, -1 the last try failed */
    uint8_t ready;         /* the lists have been read */
    uint8_t runs;          /* 2: onnxruntime.dll doesn't load, so no AI plays */
    uint8_t reserved;
    /* Version 61: in a lobby room `ai` and `like` are the room's, and SET asks the room. room: a bit each: 1 the select is
     * a room's, 2 this player may say who plays the port's CPU, 4 the Phillip there is this PC's choice. pct: how far
     * his AI is on the PC that will run him (100 he can play, -1 its download failed). */
    uint8_t room[4];
    int8_t pct[4];
} MuPhillipState;
typedef struct MuPhillipAi {
    char label[40];        /* "Fox vs Marth" */
    char plays[48], against[48], learned[24], version[16];
    uint32_t mask;         /* the fighters it plays, a bit a character */
    int8_t who, foe;       /* the first of them, and its only opponent (-1: several) */
    uint8_t single;        /* it plays one fighter */
    uint8_t here;
    int8_t download;       /* 1 waiting, 2 downloading, -1 the last try failed */
    uint8_t percent, delay, reserved;
    int32_t mb;
    int32_t likes;         /* players it can play like; -1 not known until it is here */
} MuPhillipAi;
typedef struct MuPhillipPreset {   /* version 60 */
    char name[24];         /* "Master" */
    int8_t kind;           /* 0 Auto, 1 a level (one AI for every match), 2 Basic, 3 a pro */
    int8_t who;            /* a pro's fighter, the only one they play; -1 */
    int8_t costume;        /* and costume */
    uint8_t reserved;
} MuPhillipPreset;
enum { MU_PHILLIP_STATE = 0, MU_PHILLIP_LIST, MU_PHILLIP_AI, MU_PHILLIP_PICK, MU_PHILLIP_LIKE, MU_PHILLIP_SET,
       MU_PHILLIP_DOWNLOAD, MU_PHILLIP_REFRESH, MU_PHILLIP_WANT, MU_PHILLIP_PRESETS, MU_PHILLIP_PRESET,
       MU_PHILLIP_MATCH };
enum { MU_PHILLIP_PRESET_ID = 100000 };

typedef struct MuHostApi {
    uint32_t version;   /* MU_HOST_API_VERSION */

    /* ---- diagnostics ---- */
    void (*log)(const char* text);
    void (*panic)(const char* file, int32_t line, const char* message);

    /* ---- time ----
     * ticks() is the console timebase: monotonic, 40.5 MHz, and under --time-base it is a pure
     * function of the frame count so two runs agree. boot_time() is the console epoch value the
     * game's calendar functions work from. */
    uint64_t (*ticks)(void);
    uint64_t (*boot_time)(void);

    /* ---- the point where the host gets to run ----
     * The game is single-threaded and spins waiting for things the hardware used to finish on its
     * own, so every one of those spins calls poll(): the host delivers disc completions, audio,
     * alarms and the retrace here, in the order the console's interrupts would have. */
    void (*poll)(void);

    /* ---- graphics ----
     * The game's own GX library builds the command stream, exactly as it did on the console; these
     * bytes are that stream. The host decodes them into draws (the same decoder the recompiled
     * build uses). */
    void (*gx_fifo)(const uint8_t* data, uint32_t size);
    /* The video interface: which framebuffer to show, and where in the field we are. */
    void (*vi_configure)(uint32_t width, uint32_t height, uint32_t interlaced);
    void (*vi_set_next_framebuffer)(void* xfb);
    void (*vi_flush)(void);
    uint32_t (*vi_retrace_count)(void);
    uint32_t (*vi_next_field)(void);
    void (*vi_set_black)(int32_t black);
    /* Blocks, running poll(), until the retrace count moves. */
    void (*vi_wait_retrace)(void);

    /* ---- input ---- */
    void (*pad_read)(MuPadStatus out[4]);
    /* on: 0 off; else bit 0, and in bits 8-11 which controllers Options > Rumble allows (bit 8: controller 1; none
     * set: all). In a lobby room `port` is the room port, and the host knows which controller plays it. */
    void (*pad_rumble)(int32_t port, int32_t on);

    /* ---- disc ----
     * The host owns the image. Paths are resolved through the disc's own filesystem table, so the
     * game's entry numbers are the console's. */
    int32_t (*disc_entrynum)(const char* path);
    int32_t (*disc_file)(int32_t entrynum, uint32_t* start, uint32_t* length);   /* nonzero: found */
    /* Completion is delivered from poll(), after the same virtual delay the recompiled build uses,
     * so the game sees the timing it saw on the console. */
    void (*disc_read)(uint32_t offset, void* dst, uint32_t size, MuDiscDone done, void* user);
    int32_t (*disc_status)(void);
    uint32_t (*disc_id)(void* out, uint32_t size);

    /* ---- memory card ----
     * Slot A as a folder of .gci files, the way the shipped build already stores it. */
    int32_t (*card_probe)(int32_t chan, int32_t* memSize, int32_t* sectorSize);
    int32_t (*card_mount)(int32_t chan);
    int32_t (*card_unmount)(int32_t chan);
    int32_t (*card_open)(int32_t chan, const char* filename, int32_t* file_no, uint32_t* length);
    int32_t (*card_close)(int32_t chan, int32_t file_no);
    int32_t (*card_create)(int32_t chan, const char* filename, uint32_t size, int32_t* file_no);
    int32_t (*card_delete)(int32_t chan, const char* filename);
    int32_t (*card_rename)(int32_t chan, const char* old_name, const char* new_name);
    int32_t (*card_read)(int32_t chan, int32_t file_no, void* dst, uint32_t length, uint32_t offset);
    int32_t (*card_write)(int32_t chan, int32_t file_no, const void* src, uint32_t length, uint32_t offset);
    int32_t (*card_stat)(int32_t chan, int32_t file_no, void* stat, uint32_t stat_size);
    int32_t (*card_set_stat)(int32_t chan, int32_t file_no, const void* stat, uint32_t stat_size);
    int32_t (*card_free_blocks)(int32_t chan, int32_t* byte_not_used, int32_t* files_not_used);
    int32_t (*card_format)(int32_t chan);

    /* ---- audio ----
     * The game's AX library runs natively and builds its command list in memory; the host's mixer
     * reads it when the mail arrives, exactly as the DSP did. */
    void (*ai_init_dma)(void* buffer, uint32_t length);
    void (*ai_start_dma)(int32_t on);
    void (*ai_set_sample_rate)(uint32_t rate48khz);
    void (*ai_set_stream_volume)(int32_t left, int32_t right);
    void (*dsp_mail)(uint32_t mail);
    uint32_t (*dsp_mail_pending)(void);
    /* Audio RAM: the console's separate ARAM; native runs may expose a larger host backing. */
    void* (*aram_base)(void);
    uint32_t (*aram_size)(void);
    void (*aram_dma)(int32_t to_aram, void* mainmem, uint32_t aram_offset, uint32_t length);

    /* Native-only process storage for host-layout metadata that must not consume the game's
     * console-sized audio heap. NULL for hosts that do not run MU_NATIVE. */
    void* (*native_alloc)(uint32_t size);
    void (*native_free)(void* ptr);

    /* ---- machine ---- */
    uint32_t (*mem1_size)(void);
    int32_t (*sound_mode)(void);              /* 0 mono, 1 stereo */
    void (*set_sound_mode)(int32_t mode);
    int32_t (*progressive_mode)(void);
    void (*set_progressive_mode)(int32_t mode);
    int32_t (*reset_code)(void);
    int32_t (*reset_switch)(void);
    void (*stop)(int32_t reason, int32_t code);   /* MU_STOP_* */

    /* ---- scripted runs (version 2) ---- */
    /* The match a --match run asked for, or NULL for an ordinary run. */
    const MuMatchOverride* (*match_override)(void);

    /* ---- scripted runs (version 3) ----
     * The seed a --rng-seed run asked for. *has_value is set to 0 by the game before calling
     * (an older or non-conforming host that fills *seed without touching *has_value would
     * otherwise look like it asked for seed 0); the host sets it to 1 and fills *seed only when
     * --rng-seed was given. NULL for a host built before version 3, same as match_override for
     * version 2: the game must check for NULL before calling. */
    void (*rng_seed_override)(uint32_t* seed, int32_t* has_value);
    /* Marks "the match's rules and players are now finalised" as the instant an @match-relative
     * script section starts counting from (mirrors what an online match reaching frame 1 already
     * does for input_mark_match_start on the host side). The game calls this once, right where it
     * calls rng_seed_override, regardless of whether --rng-seed was given, so @match sections work
     * the same way for a scripted offline run as they already do online. NULL for a host built
     * before version 3. */
    void (*mark_match_start)(void);

    /* Version 5. Optional diagnostic sidecar from the native HSD_PObj submission path. */
    void (*native_render_scope_event)(const MuNativeRenderScopeEvent* event);

    /* Version 6. Native authored pose capture. Snapshot arrays are valid only during this call.
     * Version 7 appends the envelope (skinned) fields to MuNativePoseSnapshot. */
    int32_t (*native_pose_capture_enabled)(void);
    void (*native_pose_snapshot)(const MuNativePoseSnapshot* snapshot);

    /* Version 8. Game-side options the player can change at any time (settings panel): the native
     * equivalents of the Legacy build's port Gecko codes. Read when the game uses them. */
    uint32_t (*game_options)(void);
    /* Nonzero while the host wants each draw's owning player (the missed L-cancel indicator). The
     * game then marks its fighter draws with the private FIFO token 0xF1 <slot> ... 0xF1 0xFF. */
    int32_t (*native_owner_tracking)(void);
    /* The settings panel's Music level, 0-100 (100 leaves the game's own music volume unchanged). On
     * Legacy it drives the Slippi jukebox; the native game scales its music voice group by it. */
    uint32_t (*music_volume)(void);

    /* Version 9. Slippi replay playback. replay_start is NULL-returning when no --replay was given
     * (and the whole group may be NULL on an older host: the game checks). */
    const MuReplayStart* (*replay_start)(void);
    /* The replay's data for one frame index (-123 is the first). */
    void (*replay_frame)(int32_t frame, MuReplayFrame* out);
    /* Nonzero when the replay has player `port` on `frame` (a teams stock steal). */
    int32_t (*replay_stock_steal)(int32_t frame, int32_t port);
    /* One Slippi event (command byte and payload) for the recording of the played-back game. */
    void (*replay_event)(uint8_t command, const uint8_t* payload, uint32_t size);
    /* The match is over: the host writes the recording and exits. */
    void (*replay_finished)(void);

    /* Version 10. Nonzero while the host pairs draws between simulation frames (sub-frame
     * animation). HSD_PObjDisp then brackets every PObj with the private FIFO token 0xF0 and names
     * the joint it draws, so a draw keeps its identity when other draws come and go. */
    int32_t (*native_draw_identity)(void);

    /* Version 12. The native game may use the existing Slippi matchmaking and pad transport.
     * Payloads are the same big-endian EXI command payloads used by regular Slippi clients.
     * Returns 0 on success, -1 for an unknown command, -2 for invalid bounds, and -3 for a
     * command that needs a native rollback implementation. In particular, B1/B2 (console-memory
     * savestates) MUST NOT be used by the native game. `response_size` is always initialized. */
    int32_t (*slippi_command)(uint8_t command, const uint8_t* payload, uint32_t payload_size,
                              uint8_t* response, uint32_t response_capacity,
                              uint32_t* response_size);

    /* Version 13. Native online play. The game calls resim_phase(1) right after a rollback load,
     * before it re-simulates frames, and resim_phase(0) when it returns to real time. In between
     * the host must not advance time, fire alarms, tick audio, retrace or present. */
    void (*resim_phase)(int32_t entering);
    /* Test harness only (--online-test): the online match to enter without menus. Returns 1 and
     * fills *out when one is pending, 0 otherwise. */
    int32_t (*online_test_match)(MuOnlineMatch* out);

    /* Version 16. The idle part of the wait for the next retrace, one audio period at a time.
     * VIWaitForRetrace calls it while it returns nonzero and delivers pending events after each
     * call: the host waits until the real time of the next audio (AI) deadline before that retrace,
     * advances the console clock to it and plays the block, so the game's DMA-done handler mixes the
     * next block then, as the console's AI interrupt did, instead of three blocks in a burst after
     * the retrace. Returns 0 when no deadline is left before the retrace, or when pacing is off. */
    int32_t (*vi_idle_step)(void);

    /* Version 17. The third option word (MU_GAME_OPTION3_*). During replay playback, the word the
     * replay was recorded with ("muOptions3"). */
    uint32_t (*game_options3)(void);

    /* Version 18. Display-only options (MU_DISPLAY_OPTION_*), read live each draw. Never recorded
     * in a replay and never sent to an opponent: nothing the simulation reads follows them. */
    uint32_t (*display_options)(void);

    /* Version 19. Audio options (MU_AUDIO_OPTION_*), read live once per sound frame. Never recorded
     * in a replay; the host leaves EARLY_KEYON out during online matches and replay playback, because
     * early key-on lets the game see a sound finish one tick sooner (crowd loops, a stage text box). */
    uint32_t (*audio_options)(void);

    /* Version 20. How much wider the presented picture is than the game's own camera sees: True
     * widescreen widens in the renderer, so the game's cameras stay 73:60 (1 when it is off). A camera
     * that renders into a texture the stage maps back onto the scene (Fountain of Dreams' reflection)
     * widens by this so the image covers the widened water. Display only. */
    float (*picture_widen)(void);

    /* Version 22. Answers the memory-card scene's create/created prompts for the player (phase 2
     * decides whether our host uses it). The game still probes, creates and writes the save itself. */
    int32_t (*card_boot_confirm)(uint32_t channel, uint32_t decision);
    /* Version 22. Session-gated diagnostic environment; NULL means unset. */
    const char* (*test_getenv)(const char* name);

    /* Version 46 (ours). The port's rows in Melee's own menus: Options > Port Settings and Data >
     * Replay, each opening the host's in-game menu (the Recomp has the same rows, options_entry.h).
     * port_menu_rows: nonzero when the in-game menu can open in this session (read at each main-menu
     * scene entry); zero or NULL keeps the vanilla menus. */
    int32_t (*port_menu_rows)(void);
    /* A on one of those rows: the host opens its in-game menu between two frames, on `page` ("main"
     * or "replays", ours too: "lobby", or "lobby@n" when controller n (0-3) pressed Online > Lobby, the lobby's
     * player from then on). The game has already played its forward sound and stays in its menu. */
    void (*port_menu_open)(const char* page);
    /* A plate label made from the letters of the game's own plate labels: `labels[n]` is image n of
     * MenMainCursor_Top's label animation (IA4 pixels as they are in memory; NULL when missing).
     * Writes a 176x30 IA4 picture, whole 8x4 tiles (5,632 bytes), to `out`. Nonzero on success. */
    int32_t (*port_menu_label)(const char* text, const MuPlateLabelImage* labels, uint32_t count, uint8_t* out,
                               uint32_t out_size);
    /* A description line in the game's SIS text, in the look of `model` (one of the game's own
     * one-line descriptions; up to `model_size` bytes readable). Nonzero on success, *out_size set. */
    int32_t (*port_menu_description)(const char* text, const uint8_t* model, uint32_t model_size, uint8_t* out,
                                     uint32_t out_capacity, uint32_t* out_size);

    /* Version 47 (ours). The lobby's room (MuLobbyView above). lobby_view: nonzero while this game's
     * player is in a lobby room (out filled); zero: no lobby, the select is vanilla's. */
    int32_t (*lobby_view)(MuLobbyView* out);
    /* What the player did on the select or the stage select; the lobby's owner decides, and the next
     * view shows the result. */
    void (*lobby_request)(const MuLobbyRequest* request);
    /* The lobby screen the game is on (MU_LOBBY_SCREEN_*). While not NONE the host moves the player's
     * controller to the view's hand_port and shows the other ports' controllers as unplugged (in a
     * match, their inputs come over the connection). */
    void (*lobby_screen)(int32_t screen);
    /* Online > Lobby: op MU_LOBBY_MENU_* (JOIN with `code`, else NULL), then the lobby's state in *out.
     * Nonzero when the op was done (STATUS: always). */
    int32_t (*lobby_menu)(int32_t op, const char* code, MuLobbyMenu* out);
    /* Version 48 (ours). Called on the game's thread with each frame finished, just before its display copy: the
     * host may draw into the frame (GX commands through gx_fifo, its state saved and put back around them). The
     * lobby's Training + live view draws the room's match small in the bottom right. */
    void (*frame_overlay)(void);
    /* Version 49 (ours). Training CE's Lab savestates (shim/mu_training_ce.c): MU_LAB_STATE_SAVE keeps the match's
     * whole state (the spans a rollback snapshot covers), _LOAD puts it back (at the top of an engine frame, the
     * game's alarms held), _FORGET drops it (the match ended). Nonzero when done. */
    int32_t (*lab_state)(int32_t op);
    /* Version 50 (ours). Training CE's event records, by event (TM-CE's events counted over its pages): READ gives
     * *score, STORE keeps it, PLAYED marks the event played. Nonzero when the event has been played. They are the
     * host's, in a file beside the save, so Event Match's own records in the save stay as they are. */
    int32_t (*training_ce_record)(int32_t op, int32_t slot, int32_t* score);
    /* Version 51 (ours). The game library's function that is at `console_address` on the console, or NULL: from
     * melee_game.confn beside the library (tools/console_functions.py). For Training CE recordings exported on a
     * console (training_ce/shim/mu_tmce_console.c). */
    void* (*console_function)(uint32_t console_address);
    /* Version 52 (ours). Solo practice from a lobby (shim/mu_practice.c), op MU_PRACTICE_*:
     * GO, asked each frame under the lobby's screen and on a room's select: nonzero when the practice buttons were
     *    pressed, *io says what opens.
     * POLL, each frame while practising (page, event and scene say where): nonzero when the player is called back,
     *    1 to the lobby's page, 2 to the room's select. The game leaves the scene.
     * OVER, out of practice (scene: POLL's answer when that was why, 0 when the player left by themselves): 1 or 2,
     *    where to.
     * ROOM, each frame while practising: how far Training CE's parts make room for the window at the top right (the
     *    room's match, or a notice), 0-256.
     * HINT, on a room's select: nonzero when the player may practise from there; page: their place in the room's line
     *    (0 not in it); character, costume, opponent, opponent_costume: the practice buttons' names, 15 letters. */
    int32_t (*practice)(int32_t op, MuPractice* io);
    /* Version 53 (ours). A VS match is about to be built (shim/mu_phillip.c): the CPUs whose controllers the host
     * plays (Phillip's AI), a bit a player. The game builds those as players. players NULL: a match the host can't
     * see (not recorded, a replay); always 0, and what the last match had is over. */
    int32_t (*match_start)(const MuMatchSlot players[4]);
    /* Version 54 (ours). The results screen's highlights (shim/mu_results.c), op MU_RESULTS_*:
     * OPEN, as the screen is entered: nonzero when the host has the finished match; it begins to load it.
     * STEP, each frame: MU_RESULTS_NONE (nothing to show), _LOADING or _READY. io->play: the reel goes one frame on
     *    (the host fills by, who, ko and bright), and its picture is drawn in x0..y1 (of 640 by 480) over this frame.
     *    The big window's tabs (version 59): the host runs and draws their insides; MU_RESULTS_BACK: B left the window;
     *    MU_RESULTS_PRACTISE: lab_part's GO answers now, the game goes to it from here.
     * CLOSE, as the screen is left. */
    int32_t (*results)(int32_t op, MuResults* io);
    /* Version 55. A part of a replay in Training CE's Lab (the launcher's replay timeline; shim/mu_lab_part.c):
     * GO, each frame of the main menu: 1 when the launcher's "Practice in Training CE" was pressed; io is the part.
     * LOAD, the Lab's match starts with the recording `entry` (its place on the disc): 1 when that is a part of a
     *    replay; replay_start and replay_frame then answer from it, the player as port 0 and the opponent as port 1.
     * PLAYED: the replay has been played up to the part and its inputs read: replay_start answers no more.
     * DELETE, the import screen's X: 1 when the file was a part of a replay and is gone. */
    int32_t (*lab_part)(int32_t op, int32_t entry, MuLabPart* io);
    /* Version 56 (ours). Who plays a CPU, for the character select's window (shim/mu_phillip_menu.c), op MU_PHILLIP_*.
     * Never reads a file or the network on the game's thread.
     * STATE io MuPhillipState: 1 when it changed since io->serial (0: all of it), and io is filled; else 0. Each frame.
     * LIST a: 0 the downloaded AIs, 1 the server's others; b: the character whose AIs come first; io int32_t[512]: how many.
     * AI a: its number, io MuPhillipAi: 1, or 0 when it is gone.
     * PICK a: who plays (as in SET), b: the port's character | (its opponent's + 1) << 8 (0: none): the AI that would play
     *    now, one of the downloaded, 0 none. WANT, the same: the AI it wants for that match, downloaded or not, 0 none.
     * PRESETS a: a character, io int32_t[32]: the presets in the list's order, that fighter's pro first after Auto; how many.
     * PRESET a: its number, io MuPhillipPreset: 1, or 0 when there is none.
     * LIKE a: its number (Auto and the presets: any downloaded AI that plays character b, -1 any), io char[512][24]: the players, how many.
     * SET a: the port, b: who plays it, io char[24] the player he plays like (not for 0): kept in the settings.
     * MATCH a: a port, b: who plays its CPU in the matches from here on, in place of the settings, which stay as they are
     *    (Stadium's event; b 0: Melee's CPU); io, when players are on other PCs, int32_t: the controller here whose
     *    place he takes on that port (-1: he plays it on another PC); a -1: the settings again. 1; a host without it answers 0.
     * DOWNLOAD a: its number, b: 1 before those waiting. REFRESH: the server's list again. */
    int32_t (*phillip)(int32_t op, int32_t a, int32_t b, void* io);
    /* Version 57 (ours). Slippi's statistics of the finished match, for the results screen's cards (results OPEN begins
     * to work them out): 1 and filled, a port each; 0 not yet; -1 there are none. */
    int32_t (*match_stats)(MuMatchStats out[4]);
    /* Version 62 (ours). Files a match has just loaded, before anything of them is drawn (shim/mu_cosmetics.c): the
     * host may write a player's own colours over the file's (docs/cosmetics-2026-12-22.md). player -1: the stage's file,
     * alone (a match begins); else a fighter's two, their costume's and their own data's. */
    void (*cosmetics)(const MuLoadedFile* files, int32_t count);
    /* Version 63 (ours). The costumes players added, and the pictures that go with a skin (shim/mu_cosmetics.c). */
    int32_t (*cosmetics_ask)(MuCosmeticsAsk* ask);
    /* Version 64 (ours). A lobby's players in a Training CE event, op MU_EVENT_ROOM_*. */
    int32_t (*event_room)(int32_t op, MuEventRoom* io);
    /* Version 66 (ours). The port's audio settings on Melee's own Options > Sound (shim/mu_sound_menu.c), op MU_SOUND_*:
     * OPEN: 1 when this session has them (0: the screen is the game's alone); the sound devices are looked up meanwhile.
     * GET a: a setting; its value (the device: its place in the list, 0 Windows' default). SET a, b: a value, kept; the
     *    volume is heard at once, the output, buffer and device a moment after the last change.
     * DEVICES: how many, Windows' default among them. DEVICE_NAME a, io char[MU_SOUND_NAME]: in the game font's letters.
     * CLOSE, the screen is left: what changed takes effect and is saved.
     * Since version 78 the setting MU_SOUND_VOICES: 0 the game's own language's, 1 Japanese, 2 English. The game asks for it
     * whenever it loads its sounds (lb/lbaudio_ax.c), not only on the screen. */
    int32_t (*sound_menu)(int32_t op, int32_t a, int32_t b, void* io);
    /* Version 67 (ours). The lobby's profiles from the game's side, op MU_PROFILE_*:
     * OPEN a: the profile window of the player of this PC on port a, over the room's select; 1 when it opens (it is up
     *    while MuLobbyView::profile_port says so).
     * TAGS a, io char[a][MU_PROFILE_TAG]: the save's name tags in their order, for the profile maker's Tag.
     * NEW_TAG io char[MU_PROFILE_TAG]: 1 and a tag made in the profile maker, for the game to save. */
    int32_t (*lobby_profile)(int32_t op, int32_t a, void* io);
    /* Version 69 (ours). The port's video settings, CRT ones among them, on Melee's own Options > Screen Display, named
     * Video (shim/mu_video_menu.c), op MU_VIDEO_OP_*:
     * OPEN: MU_VIDEO_CAN when this session has them (0: the screen is the game's alone). GET a: a setting's value.
     * SET a, b: one that takes effect while the picture runs (FLIP, REFLEX, TOP ... ROOM), at once.
     * SIZES io int32_t[24]: the window sizes for the shape set now, width and height; how many.
     * TRY a, b: any other: the picture starts again with it, and it is not saved until KEEP. UNDO: all as before TRY.
     * STATUS io MuVideoStatus. RESET: the frames are counted from 0. LOAD a: that many ms of work, now (the test's own).
     * MISTER: looks for one on the network; GET MU_VIDEO_MISTER 1 is the one in use, TRY it with 1 the one found.
     * CLOSE, the screen is left: a setting still asked about is undone; what changed is saved. */
    int32_t (*video_menu)(int32_t op, int32_t a, int32_t b, void* io);
    /* Version 71 (ours). The controllers' settings on Melee's own Options > Rumble, named Controllers
     * (shim/mu_controllers*.c), op MU_CTL_OP_*. A controller is a number as MU_CTL_KEYBOARD * 4.
     * OPEN: 1 when this session has them (0: the screen is the game's alone).
     * FRAME io MuControllersStatus: all of it, as the game's last read of the controllers found it.
     * DEVICE a: a controller, io MuControllerDevice: its buttons and numbers.
     * SET a: a controller, b: a number of its, io int32_t: into effect at once.
     * SEAT a: a controller, b: the port it plays as, 4 none; whoever played there goes where it came from.
     * CARRY a: 1 while a controller is moved by hand or a question is open: nobody gets or loses a port by itself.
     * CAPTURE a: a controller, b: an action: its next button, or stick direction, is that action's from then on, by the
     *    controller ruleset; FRAME's `capture` has the answer. a 0: no longer.
     * FOCUS a: the controller FRAME's `focus`, `raw` and `depth` are about. RESET a: all of it as at first.
     * ROUND a: 0 the control stick, 1 the C-stick of FOCUS's; b MU_CTL_MIDDLE: let go, now (0: it isn't), and measured from
     *    here on; KEEP: the ring as it is (0: not closed yet); DROP: as before.
     * OPTION a: MU_CTL_BACKGROUND ..., b: its value. QUIET a: 1: the menu and clip buttons do nothing meanwhile.
     * CLOSE, the screen is left. What changed is saved, a second after its last change or here. */
    int32_t (*controllers_menu)(int32_t op, int32_t a, int32_t b, void* io);

    /* ---- the game library's work memory (version 72) ----
     * Zeroed memory of the library's own, outside its image, for its large buffers (mu_work.h). Always there, and where a
     * texture can be: in the first 512 MB from 0x80000000. `size` gets its length. */
    void* (*work_memory)(uint32_t* size);

    /* ---- Training CE's event menu (version 73) ----
     * Its television's recorded example. Once a frame of the menu, with the clip and the
     * frame of it wanted and where it is shown; NULL when the menu is left. 0: there is none, 1: not ready yet, 2: ready,
     * and what the player held on that frame is in `io`. */
    int32_t (*event_clip)(MuEventClip* io);

    /* ---- the online settings (version 74) ----
     * Online Play > Settings and Options > Online (shim/mu_online_settings*.c), op MU_ONLINE_OP_*. Never waits for a file or
     * the network on the game's thread.
     * OPEN: 1 when this session has them. GET a: a setting's value; SET a, b: a value, into effect at once.
     * STATUS io MuOnlineStatus: the two accounts, each frame.
     * LOG_IN: looks for the account signed in to Slippi Launcher. LOG_OUT: Slippi's account is forgotten until LOG_IN.
     * SIGN_IN: asks YouGame for a code, and drops one that isn't approved yet; the code goes to the clipboard and YouGame's
     *    page opens in the browser. CANCEL: stops waiting for it. SIGN_OUT. CLOSE, the pages are left: what changed is saved. */
    int32_t (*online_menu)(int32_t op, int32_t a, int32_t b, void* io);

    /* ---- Training CE's event menu's television (version 75) ----
     * Draws the frame event_clip last chose, where it said, into the game's own command stream: from the menu's draw, after
     * the game's buffered commands are sent (mu_wg_flush). The drawing state is as it was after it. */
    void (*event_clip_draw)(void);

    /* ---- a lobby room's Stadium contest (version 81) ----
     * How it goes, a few times a second while it is on; NULL when this PC has left it. */
    void (*contest_news)(const MuContestNews* news);
} MuHostApi;

/* The online settings (MuHostApi::online_menu, version 74). */
enum { MU_ONLINE_OP_OPEN, MU_ONLINE_OP_GET, MU_ONLINE_OP_SET, MU_ONLINE_OP_STATUS, MU_ONLINE_OP_LOG_IN, MU_ONLINE_OP_LOG_OUT,
       MU_ONLINE_OP_SIGN_IN, MU_ONLINE_OP_CANCEL, MU_ONLINE_OP_SIGN_OUT, MU_ONLINE_OP_CLOSE };
/* DELAY 1-9, OFFLINE 0-9; CHAT 0 on, 1 Direct only, 2 off; SKINS 0 only this player's, 1 everyone's; the others 0 or 1. */
enum { MU_ONLINE_DELAY, MU_ONLINE_OFFLINE, MU_ONLINE_AUTO, MU_ONLINE_VARIABLE, MU_ONLINE_SUGGEST, MU_ONLINE_CHAT, MU_ONLINE_SPECTATORS,
       MU_ONLINE_PING, MU_ONLINE_SKINS, MU_ONLINE_EARLY, MU_ONLINE_SETTINGS };
enum { MU_SLIPPI_OUT, MU_SLIPPI_IN, MU_SLIPPI_LOOKING, MU_SLIPPI_NONE };   /* NONE: looked, and there is no account */
enum { MU_YOUGAME_OUT, MU_YOUGAME_IN, MU_YOUGAME_CHECKING, MU_YOUGAME_ASKING, MU_YOUGAME_CODE, MU_YOUGAME_FAILED };
typedef struct {
    int32_t slippi;          /* MU_SLIPPI_* */
    int32_t yougame;         /* MU_YOUGAME_* */
    int32_t left;            /* CODE: how much of its time is left, in thousandths */
    int32_t ran_out;         /* OUT: the last code ran out before it was approved */
    char slippi_name[32], slippi_code[16];   /* IN, in the letters the game's font has */
    char name[32], code[16];
    char user_code[12];      /* CODE: "ABCD-EFGH" */
    char message[96];        /* FAILED: why */
} MuOnlineStatus;

/* Options > Controllers (MuHostApi::controllers_menu, version 71). A controller: its kind times 4 and its number, 0 none. */
enum { MU_CTL_NONE, MU_CTL_KEYBOARD, MU_CTL_XBOX, MU_CTL_PS, MU_CTL_GC, MU_CTL_SWITCH, MU_CTL_BOX, MU_CTL_KINDS };
enum { MU_CTL_OP_OPEN, MU_CTL_OP_FRAME, MU_CTL_OP_DEVICE, MU_CTL_OP_SET, MU_CTL_OP_SEAT, MU_CTL_OP_CARRY, MU_CTL_OP_CAPTURE,
       MU_CTL_OP_FOCUS, MU_CTL_OP_RESET, MU_CTL_OP_ROUND, MU_CTL_OP_OPTION, MU_CTL_OP_QUIET, MU_CTL_OP_CLOSE };
/* What a button can do, in the order of the settings file's (host::BindAction). */
enum { MU_CTL_A, MU_CTL_B, MU_CTL_X, MU_CTL_Y, MU_CTL_Z, MU_CTL_START, MU_CTL_L, MU_CTL_R, MU_CTL_DU, MU_CTL_DD, MU_CTL_DL, MU_CTL_DR,
       MU_CTL_CU, MU_CTL_CD, MU_CTL_CL, MU_CTL_CR, MU_CTL_SU, MU_CTL_SD, MU_CTL_SL, MU_CTL_SR, MU_CTL_LA, MU_CTL_RA, MU_CTL_MODX,
       MU_CTL_MODY, MU_CTL_LIGHT, MU_CTL_MID, MU_CTL_STICKMOD, MU_CTL_ACTIONS };
/* A controller's own numbers, in percent. The ones from CLICK on are how deep an action's input counts: L's and R's click, a
 * button's depth on the light press; MU_CTL_DEPTH + an action, any other's. */
enum { MU_CTL_SDEAD, MU_CTL_SRANGE, MU_CTL_CDEAD, MU_CTL_CRANGE, MU_CTL_PUSH, MU_CTL_LSTART, MU_CTL_LTOP, MU_CTL_RSTART, MU_CTL_RTOP,
       MU_CTL_LCLICK, MU_CTL_RCLICK, MU_CTL_LDEP, MU_CTL_RDEP, MU_CTL_VALUES, MU_CTL_DEPTH = 32 };
enum { MU_CTL_BACKGROUND, MU_CTL_MENU, MU_CTL_CLIP, MU_CTL_MENU_BUTTONS, MU_CTL_CLIP_BUTTONS, MU_CTL_OPTIONS };
enum { MU_CTL_LISTENING = 1, MU_CTL_PLACED, MU_CTL_REFUSED, MU_CTL_CANCELLED };   /* MuControllersStatus::capture */
enum { MU_CTL_MIDDLE, MU_CTL_KEEP, MU_CTL_DROP };                                 /* MU_CTL_OP_ROUND's b */
typedef struct {
    int port;                /* where it plays, -1 nowhere */
    unsigned int actions;    /* what it presses, a bit an action */
    unsigned short button;   /* as the game reads it: PAD_BUTTON_*, sticks 80 a full push, triggers 140 */
    signed char sx, sy, cx, cy;
    unsigned char l, r;
} MuControllerPad;
typedef struct {
    unsigned int here;       /* plugged in: a bit a controller */
    int port[4];             /* who plays as it */
    int last, presses;       /* the controller that pressed a button last, and how many presses there were */
    int asks;                /* one that pressed a button with all four ports taken; told once */
    int capture, other;      /* of the last CAPTURE; the action that traded places (-1), or that has the button already */
    MuControllerPad pad[4];
    MuControllerPad focus;   /* FOCUS's own, whether or not it plays; the game may not see what it does now */
    signed char raw[4];      /* its sticks before they are calibrated or cut, 127 a full push */
    unsigned char depth[MU_CTL_ACTIONS];   /* how far each action's input is pressed, 255 all the way */
    char pressed[4][12];     /* each port's newest press still held, by the controller's own name, */
    signed char does[4];     /* and what it does, -1 none */
    int option[MU_CTL_OPTIONS];
    int closed;              /* the stick being measured: its ring is closed */
    float ring[34];          /* its middle and its edge 32 ways, 1 a full push */
    /* Since version 80. A GameCube controller's sticks and triggers as it sends them, nothing taken off (sent_ok 0: not known):
     * a PhobGCC shows its settings there, 127 its middle. */
    unsigned char sent[6];   /* stick x, y, C-stick x, y, L, R */
    unsigned char sent_ok;
} MuControllersStatus;
typedef struct {
    char name[MU_CTL_ACTIONS][12];   /* each action's button, in the block letters; "" none */
    unsigned char travels[MU_CTL_ACTIONS];   /* 1: that can be pressed part of the way */
    unsigned char depth[MU_CTL_ACTIONS];     /* and where it counts as pressed, percent */
    unsigned int can;                /* the actions it has inputs for */
    int own;                         /* sticks and triggers of its own to set */
    int value[MU_CTL_VALUES];
    int measured[2];                 /* a stick is calibrated */
    float ring[2][34];
} MuControllerDevice;

enum { MU_VIDEO_OP_OPEN, MU_VIDEO_OP_GET, MU_VIDEO_OP_SET, MU_VIDEO_OP_SIZES, MU_VIDEO_OP_TRY, MU_VIDEO_OP_KEEP, MU_VIDEO_OP_UNDO,
       MU_VIDEO_OP_STATUS, MU_VIDEO_OP_RESET, MU_VIDEO_OP_LOAD, MU_VIDEO_OP_MISTER, MU_VIDEO_OP_CLOSE };
/* The settings, in the order of the menu's sections. A value is its place among the choices, or the number itself. */
enum { MU_VIDEO_OUTPUT, MU_VIDEO_MISTER, MU_VIDEO_LZ4, MU_VIDEO_LINES, MU_VIDEO_TVTYPE, MU_VIDEO_CLOCK, MU_VIDEO_DISPLAY,
       MU_VIDEO_WINDOW, MU_VIDEO_SYNC, MU_VIDEO_VRRDELAY, MU_VIDEO_FLIP, MU_VIDEO_REFLEX, MU_VIDEO_TOP, MU_VIDEO_BOTTOM,
       MU_VIDEO_WAIT, MU_VIDEO_BUDGET, MU_VIDEO_ROOM, MU_VIDEO_TEAR, MU_VIDEO_LOAD, MU_VIDEO_ASPECT, MU_VIDEO_WIDTH,
       MU_VIDEO_WIDE, MU_VIDEO_HPOS, MU_VIDEO_VPOS, MU_VIDEO_RESOLUTION, MU_VIDEO_AA, MU_VIDEO_TEXTURES, MU_VIDEO_SHADERS,
       MU_VIDEO_RENDERER, MU_VIDEO_DEFLICKER, MU_VIDEO_BEAM, MU_VIDEO_BRIGHT, MU_VIDEO_GAMMA, MU_VIDEO_SCAN, MU_VIDEO_START,
       MU_VIDEO_LCD, MU_VIDEO_TIMING, MU_VIDEO_SETTINGS };
enum { MU_VIDEO_CAN = 1, MU_VIDEO_CAN_CRT = 2 };   /* OPEN's answer */
/* What the program measures and finds out, for the screens that test a setting (MU_VIDEO_OP_STATUS). */
typedef struct {
    int32_t display_w, display_h, display_hz;   /* the window's display; hz in hundredths */
    int32_t window_w, window_h;
    int32_t drawn_scale;     /* times 640 x 480 */
    int32_t input_us;        /* from the controllers' read to the picture's hand-over, 0 not known yet */
    int32_t drawing_us;      /* the graphics card's work on a frame, 0 not known */
    int32_t frames, late;    /* since RESET */
    int32_t torn;            /* tears in the picture, -1: this Sync does not count them */
    int32_t tear_line;       /* the last one's, -1 none; of tear_lines */
    int32_t tear_lines;
    int32_t timed;           /* 1: frame delay, a CRT or the beam simulator times the frames: Reflex is not used */
    int32_t crt;             /* running now: 0 none, 1 on this PC, 2 a MiSTer */
    int32_t beam;            /* refreshes the beam simulator gives a frame, 0: it is not running */
    int32_t busy;            /* a new setting is being put into effect */
    int32_t left_ms;         /* until a tried setting has to be kept; it counts from when the picture is back */
    int32_t searching;       /* for a MiSTer; found: how many, -1 not looked yet */
    int32_t found;
    char mode[64];           /* the CRT's mode, or why there is none; in the game font's letters */
    char mister[32];         /* its address, "" the first one found */
} MuVideoStatus;

enum { MU_PROFILE_OPEN = 0, MU_PROFILE_TAGS = 1, MU_PROFILE_NEW_TAG = 2, MU_PROFILE_TAG = 9 };

enum { MU_SOUND_OPEN = 0, MU_SOUND_GET = 1, MU_SOUND_SET = 2, MU_SOUND_DEVICES = 3, MU_SOUND_DEVICE_NAME = 4,
       MU_SOUND_CLOSE = 5 };
enum { MU_SOUND_MASTER = 0, MU_SOUND_OUTPUT = 1, MU_SOUND_BUFFER = 2, MU_SOUND_DEVICE = 3, MU_SOUND_REPLAY = 4,
       MU_SOUND_VOICES = 5,
       MU_SOUND_NAME = 64 };

/* GO from the results screen of a lobby room answers 2: the game goes to the room's select, and from there on to the part as
 * solo practice (MuHostApi::practice GO, then this GO again). */
enum { MU_LAB_PART_GO = 0, MU_LAB_PART_LOAD = 1, MU_LAB_PART_PLAYED = 2, MU_LAB_PART_DELETE = 3 };

enum { MU_RESULTS_OPEN = 0, MU_RESULTS_STEP = 1, MU_RESULTS_CLOSE = 2 };
enum { MU_RESULTS_NONE = 0, MU_RESULTS_LOADING = 1, MU_RESULTS_READY = 2 };
enum { MU_RESULTS_LEFT = 1 << 16, MU_RESULTS_RIGHT = 1 << 17, MU_RESULTS_DOWN = 1 << 18, MU_RESULTS_UP = 1 << 19,   /* MuResults::held */
       MU_RESULTS_C_LEFT = 1 << 20, MU_RESULTS_C_RIGHT = 1 << 21, MU_RESULTS_C_DOWN = 1 << 22, MU_RESULTS_C_UP = 1 << 23 };
enum { MU_RESULTS_PLAYING = 1, MU_RESULTS_CUT = 2, MU_RESULTS_USE = 4, MU_RESULTS_CLOSEST = 8,                       /* MuResults::flags */
       MU_RESULTS_BACK = 16, MU_RESULTS_PRACTISE = 32, MU_RESULTS_SIMPLE = 64 };

enum { MU_PRACTICE_GO = 0, MU_PRACTICE_POLL = 1, MU_PRACTICE_OVER = 2, MU_PRACTICE_ROOM = 3, MU_PRACTICE_HINT = 4,
       MU_PRACTICE_SPECTATES = 5 };   /* 1: this player is in the room to spectate (no port of theirs, not in its line) */
/* MU_PRACTICE_POLL's port, bits: a fighter is behind the window; they are in an event's match, where the room's buttons
 * work (L+R+A, B, Y); Training CE's menu is open, an editor in it, or the game stands (frame advance): it uses them itself. */
enum { MU_PRACTICE_UNDER = 1, MU_PRACTICE_IN_MATCH = 2, MU_PRACTICE_MENU = 4, MU_PRACTICE_EDITOR = 8, MU_PRACTICE_STILL = 16 };

enum { MU_LAB_STATE_FORGET = 0, MU_LAB_STATE_SAVE = 1, MU_LAB_STATE_LOAD = 2 };
enum { MU_TCE_RECORD_READ = 0, MU_TCE_RECORD_STORE = 1, MU_TCE_RECORD_PLAYED = 2, MU_TCE_RECORDS = 128 };

/* Start each new sound in the sound frame being mixed now instead of the next one (5 ms sooner):
 * the game's sound callback owed at the end of a frame runs at the top of the next one, before
 * the voices are synced (axnative/AXOut.c). Offline only. */
#define MU_AUDIO_OPTION_EARLY_KEYON 0x00000001u

/* "Fountain of Dreams reflections": the native game leaves out Lagless FoD (which takes away the
 * stage's reflection, water animation and platform jets), read when the stage loads, offline and online. */
#define MU_DISPLAY_OPTION_FOD_REFLECTIONS 0x4u
/* "Freeze Final Destination": the background stays on its first form. */
#define MU_DISPLAY_OPTION_FREEZE_FD 0x10u

#define MU_GAME_OPTION_NO_SCREEN_SHAKE 0x1u   /* camera quake offset zeroed before it is applied */
#define MU_GAME_OPTION_PAL_STOCK_ICONS 0x2u   /* stock row at PAL size and height; lost stocks hide */
/* The retail game without Legacy's always-on code set (Slippi's "General Codes" and "Lagless FoD",
 * built into the native game): for parity runs against the code-free recompilation. Read once at
 * boot, as Legacy applies those codes once. */
#define MU_GAME_OPTION_VANILLA 0x4u
#define MU_GAME_OPT_SLIPPI_MENUS 0x8u
/* Slippi's optional codes that only change what is drawn (they "will not cause desyncs" online, so
 * each player keeps their own choice), native in shim/mu_gecko.c:
 * "Center Align 2P HUD": a match with only ports 1 and 2 shows their percents in the middle. */
#define MU_GAME_OPTION_CENTER_2P_HUD       0x10u
/* "Flash Red on Failed L-Cancel": the fighter flashes red after a missed L-cancel (online: only the
 * local player). */
#define MU_GAME_OPTION_FLASH_RED_LCANCEL   0x20u
/* "Show Friendly Player Indicators": online, the local player's tag reads YOU and a teammate gets the
 * ally indicator. */
#define MU_GAME_OPTION_FRIENDLY_INDICATORS 0x40u
/* The character select's Smash 64 style (shim/mu_css64.c; Data > Cosmetics > Character select), and the pose of a fighter
 * that is chosen: 0 any of the three victory poses, 1 to 3 that one, 4 the disc's "Selected". */
#define MU_GAME_OPTION_CSS64               0x100u
#define MU_GAME_OPTION_CSS64_POSE_MASK     0xE00u
#define MU_GAME_OPTION_CSS64_POSE_SHIFT    9
/* Slippi's "Widescreen 16:9" optional code, native (shim/mu_gecko.c). Only what is drawn changes,
 * so it follows each player's own setting online and in replays. */
#define MU_GAME_OPTION_WIDESCREEN          0x10000000u
/* True 16:9 is on (the renderer widens the picture; the game's cameras stay as they are). The game
 * only uses it to draw a fighter who is in the added sides, and puts the fighter's state back. */
#define MU_GAME_OPTION_TRUE_WIDESCREEN     0x20000000u
/* The language the player chose in the PC settings: 0 the game's own choice (its save), 1 Japanese,
 * 2 English. The game answers with it wherever it reads its saved language (lblanguage.c). */
#define MU_GAME_OPTION_LANGUAGE_MASK       0xC0000000u
#define MU_GAME_OPTION_LANGUAGE_SHIFT      30

/* Third option word (host API 17, game_options3). */
/* "Unlock everything" switched off (Game tab): the save file decides what is unlocked. A plain
 * option; the game ignores it in a network session (shim/mu_gecko.c mu_unlock_all). */
#define MU_GAME_OPTION3_LOCKED_CONTENT       0x80000000u

/* One writable region of game-owned state. Regions do not include the live native stack, host
 * timing, ARAM, or process allocations; callers must capture those separately for rollback. */
typedef struct MuStateRegion {
    void* address;
    uint32_t size;
} MuStateRegion;

/* Game API version 4: the game publishes its state regions for native snapshot work.
 * Version 5: and the ranges inside them that snapshots must skip. */

typedef struct MuGameApi {
    uint32_t version;   /* MU_GAME_API_VERSION */

    /* Runs the game. Returns when it stops. */
    int32_t (*run)(void);
    /* One 60 Hz tick: the host calls this from its own frame loop, inside the game's poll(). */
    void (*retrace)(void);
    /* Alarms the game registered; the host calls this with the current timebase. */
    void (*fire_alarms)(uint64_t now);
    /* The audio buffer the game handed to AI has been played. */
    void (*ai_dma_done)(void);
    /* Snapshot at a retrace boundary, before the next game update. */
    void (*state_snapshot)(MuStatePod* out);
    /* Version 3. L-cancel helper state, read when the host reads the pads. */
    void (*lcancel_view)(MuLcancelView* out);
    /* Version 4. Returns the required region count; fills up to `capacity` entries. */
    uint32_t (*state_regions)(MuStateRegion* out, uint32_t capacity);
    /* Version 5. Ranges inside the state regions that a rollback snapshot must neither save nor
     * restore: audio driver state, host-coupled shim state and the online bookkeeping itself.
     * Same calling convention as state_regions. */
    uint32_t (*state_exclusions)(MuStateRegion* out, uint32_t capacity);
    /* Version 5. The ranges a rollback snapshot covers right now: the scene's main heap, that
     * heap's descriptor, and the image's writable sections. Call it inside a match (the main heap
     * is re-created at every scene change). Same calling convention as state_regions. */
    uint32_t (*snapshot_ranges)(MuStateRegion* out, uint32_t capacity);
} MuGameApi;

/* The library's one export. The host fills `host`, the game fills `game`. */
typedef int32_t (*MuGameEntry)(const MuHostApi* host, MuGameApi* game);

#ifdef __cplusplus
}
#endif
#endif
