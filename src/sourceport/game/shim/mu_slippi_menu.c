/* Native Slippi online menus: the core.
 *
 * Legacy gets the online menus from Slippi's codes in GALE01r2.ini (the Online/Menus, Online/Slippi
 * Online Scene and Online/Static folders). This file is their native form for the parts that are not
 * screen code: the state Slippi parks in r13 slots and code caves, the host-command wrappers and
 * codecs, the boot and main-menu entry, the online submenu, and the online major (GM_HANYU_CSS
 * turned into CSS / SSS / VS / Results / Splash). Each function names the code it stands for.
 * The public contract is run-source/s6-core-api.md.
 *
 * Nothing here runs unless the host set the Slippi-menus game option; the predicates answer 0
 * and the hook sites keep their original code.
 */
#include <string.h>
#include "mu_event_online.h"

void mu_tmce_set_event_page(int page);
#include "mu_phillip_menu.h"
#include <dolphin/os.h>
#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A36.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gm_1B03.h>
#include <melee/gm/gmevent.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmresult.h>
#include <melee/gm/gmscdata.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/gm/gmvsmode.h>
#include <melee/gm/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbdvd.h>
#include <melee/lb/types.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/sislib.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbvector.h>
#include <mu_test_env.h>
#include <mu_native.h>
#include <mu_online_settings.h>
#include <mu_ranked.h>
#include <mu_ranked_setup_online.h>

int mu_online_abi_command(unsigned int command, const unsigned char* payload, unsigned int size,
                          unsigned char* response, unsigned int capacity, unsigned int* response_size);
void mu_online_abi_log(const char* text);
int snprintf(char* buffer, __SIZE_TYPE__ size, const char* format, ...);
void mu_replay_apply_game_info(StartMeleeData* data, const unsigned char* info);
extern MenuKindData mn_803EB6B0[];

enum {
    CMD_GET_MATCH_STATE = 0xB3,
    CMD_FIND_OPPONENT = 0xB4,
    CMD_SET_MATCH_SELECTIONS = 0xB5,
    CMD_OPEN_LOGIN = 0xB6,
    CMD_UPDATE_APP = 0xB8,
    CMD_GET_ONLINE_STATUS = 0xB9,
    CMD_CLEANUP_CONNECTIONS = 0xBA,
    CMD_SEND_CHAT = 0xBB,
    CMD_GET_NEW_SEED = 0xBC,
    CMD_NAME_ENTRY_INDEX = 0xBE,
    CMD_YOUGAME_RANKED = 0xFA,   /* this fork's: flags (bit 0: Ranked offered), then the header text */
    REPLY_CAPACITY = 4096,   /* the bridge refuses a smaller reply buffer */
    MSRB_SIZE = 1030,        /* Slippi 3.7.0 (Online.s MSRB_SIZE): ranked info and bot flags appended */
    MSRB_MIN_SIZE = 962,     /* 3.6.4's, what the peer-to-peer host answers: the rest reads as zero */
    OSB_SIZE = 42,
    FIGHTER_NUM = 33,        /* GetFighterNum: "no fighter" */
    ICON_ZELDA = 0x12,
    ICON_SHEIK = 0x13,
};

/* ---- flag ---- */

static int menus_flag = -1;

int mu_slippi_menus_enabled(void)
{
    if (menus_flag < 0) {
        menus_flag = (mu_game_options() & MU_OPTION_SLIPPI_MENUS) != 0;
    }
    return menus_flag;
}

/* ---- state (Slippi's r13 slots and cave bytes) ---- */

static MuSlippiMenuState slp;
static MuMatchState last_match;
static unsigned char user_name[32];
static unsigned char user_code[11];
static unsigned char reply[REPLY_CAPACITY];
static int installed;         /* the online major replaced GM_HANYU_CSS (main.asm) */
static int zelda_sheik;       /* between the online major's OnLoad and OnUnload */
static unsigned online_loads;  /* OnLoad count: the chat shim's Sheik selector keeps its icon until the next one */
static int boot_oneshot;      /* boot.asm's one-shot "first menu = online submenu" */
/* FA bit 2 (YouGame Ranked, kept unused): read by the ranked select's lines below. */
static int ranked_supported;
static int first_boot = 1;    /* OnMenuLoad's DOFST_IS_FIRST_BOOT */
/* A peer-to-peer session with menus (mu_online_p2p_menus): the first online submenu confirms Direct
 * by itself. Set in the boot menu entry and cleared by that menu's think a few frames later, both
 * before any match exists, so every rollback snapshot holds 0 and a load cannot arm it again. */
static int p2p_auto_direct;

MuSlippiMenuState* mu_slippi_state(void)
{
    return &slp;
}

/* ---- host commands (FN_EXITransferBuffer) ---- */

int mu_slippi_cmd(unsigned int cmd, const void* payload, unsigned int size, void* out,
                  unsigned int out_cap, unsigned int* out_size)
{
    unsigned int got = 0;
    int result = mu_online_abi_command(cmd, (const unsigned char*) payload, size, reply,
                                       REPLY_CAPACITY, &got);
    if (result != 0) {
        got = 0;
    }
    if (out != NULL) {
        unsigned int n = got < out_cap ? got : out_cap;
        memcpy(out, reply, n);
    }
    if (out_size != NULL) {
        *out_size = got;
    }
    return result;
}

static u32 be32(const u8* p) { return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3]; }
static void put32(u8* p, u32 v) { p[0] = (u8) (v >> 24); p[1] = (u8) (v >> 16); p[2] = (u8) (v >> 8); p[3] = (u8) v; }

/* UserDisplayFunctions FetchSlippiAppState: B9, 42 bytes {app state, name[31], code[10]}; the
 * app state goes to r13-0x505F. */
int mu_slippi_fetch_app_state(void)
{
    u8 osb[OSB_SIZE];
    memset(osb, 0, sizeof osb);
    mu_slippi_cmd(CMD_GET_ONLINE_STATUS, NULL, 0, osb, sizeof osb, NULL);
    slp.app_state = osb[0];
    memcpy(user_name, osb + 1, 31);
    user_name[31] = 0;
    memcpy(user_code, osb + 32, 10);
    user_code[10] = 0;
    return slp.app_state;
}

/* FA: flags, then six 128-byte presentation lines (YouGame Ranked, kept unused). Bit 0 offers the
 * menu row; bit 2 supports YouGame Ranked text and random-stage play. */
int mu_slippi_ranked_line(unsigned int line, char* out, unsigned int cap)
{
    u8 r[1 + 6 * 128];
    unsigned int got = 0, n, offset = 1 + line * 128;
    memset(r, 0, sizeof r);
    if (out != NULL && cap > 0) out[0] = 0;
    if (line >= 6 || mu_slippi_cmd(CMD_YOUGAME_RANKED, NULL, 0, r, sizeof r, &got) != 0 || got < 1) {
        ranked_supported = 0;
        return 0;
    }
    ranked_supported = (r[0] & 4) != 0;
    if (out == NULL) return (r[0] & 1) != 0; /* menu visibility stays independent */
    if (!ranked_supported || got <= offset || cap == 0) return 0;
    n = got - offset;
    if (n > 127) n = 127;
    if (n >= cap) n = cap - 1;
    memcpy(out, r + offset, n);
    out[n] = 0;
    return 1;
}

/* A CSS frame consumes all six lines from one bridge query. */
int mu_slippi_ranked_lines(char lines[6][128])
{
    u8 r[1 + 6 * 128];
    unsigned int got = 0, i, n, offset;
    memset(lines, 0, 6 * 128);
    memset(r, 0, sizeof r);
    if (mu_slippi_cmd(CMD_YOUGAME_RANKED, NULL, 0, r, sizeof r, &got) != 0 || got < 1) {
        ranked_supported = 0;
        return 0;
    }
    ranked_supported = (r[0] & 4) != 0;
    if (!ranked_supported) return 0;
    for (i = 0; i < 6; i++) {
        offset = 1 + i * 128;
        if (got <= offset) break;
        n = got - offset;
        if (n > 127) n = 127;
        memcpy(lines[i], r + offset, n);
    }
    return 1;
}

int mu_slippi_ranked_available(void) { return ranked_supported; }
/* ---- Online > Lobby (slippi-crt-recomp's own YouGame lobby; docs/lobby-design-2026-12-18.md) ----
 * A ninth row on the online menu opens the lobby's page on the same menu: Create lobby and Enter code
 * while no lobby is open, Enter room and Leave lobby while one is. The host holds the lobby
 * (port/runtime/online/lobby_service.h); Enter room goes to VS mode's select, which the lobby's room
 * drives (mn/mncharsel.c). The rows' labels are made from the game's letters and their description
 * lines in the game's look (mn/mnmain.c). None of Melee Unlocked's lobby or friends code is used. */
enum { OPT_LOBBY = 8, OPT_LOBBY_CREATE = 9, OPT_LOBBY_CODE = 10, OPT_LOBBY_ROOM = 11, OPT_LOBBY_LEAVE = 12,
       OPT_SETTINGS = 13,   /* after Lobby: the online settings (shim/mu_online_settings.c) */
       LOBBY_ROW = 8, LOBBY_PAGE_ROWS = 4, CODE_LENGTH = 6, TEXT_MAX = 52 };
static const char lobby_alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   /* the host's (lobby_yg.cpp) */
static int lobby_page;          /* the online menu shows the lobby's rows */
static int lobby_page_active;   /* what they were built for: a lobby open (Enter room, Leave lobby) or not */
static int typing;              /* Enter code: the code is being typed */
static int lobby_screen_due;    /* back from the room's select: open the lobby's screen on the first frame */
static int typed_at;
static int typed[CODE_LENGTH];  /* indexes into lobby_alphabet */
static char lobby_note[96];     /* a refusal, shown on its row until the hover moves */
static int lobby_note_row = -1;
static char row_text[128];
static unsigned text_serial;

int mu_slippi_menu_count(void)
{
    if (lobby_page) return LOBBY_PAGE_ROWS;
    return (mu_lobby_menu_available() ? 9 : 8) + (mu_online_settings_on() != 0);
}

int mu_slippi_settings_row(void)
{
    return mu_lobby_menu_available() ? LOBBY_ROW + 1 : 8;
}

int mu_slippi_menu_option(int row)
{
    if (lobby_page) return row >= 0 && row < LOBBY_PAGE_ROWS ? OPT_LOBBY_CREATE + row : -1;
    if (row == LOBBY_ROW && mu_lobby_menu_available()) return OPT_LOBBY;
    if (row == mu_slippi_settings_row() && mu_online_settings_on()) return OPT_SETTINGS;
    return row >= 0 && row < 8 ? row : -1;
}

static int lobby_active(const MuLobbyMenuInfo* m)
{
    return m->state == MU_LOBBY_ST_OPENING || m->state == MU_LOBBY_ST_OPEN;
}

/* Only what the game's description font has here: letters, digits, commas, periods and spaces. */
static void put_text(char* out, unsigned cap, const char* text)
{
    unsigned n = 0;
    for (; *text != 0 && n + 1 < cap && n < TEXT_MAX; ++text) {
        char c = *text;
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ',' ||
                 c == '.' || c == ' ';
        out[n++] = ok ? c : (c == ':' || c == ';' || c == '!' || c == '?') ? '.' : ' ';
    }
    out[n] = 0;
}

const char* mu_slippi_menu_row_label(int row, int* which)
{
    static const char* const names[] = { "Lobby", "Create lobby", "Enter code", "Enter room", "Leave lobby" };
    int opt = mu_slippi_menu_option(row);
    if (opt < OPT_LOBBY || opt > OPT_LOBBY_LEAVE) return NULL;
    if (which != NULL) *which = opt - OPT_LOBBY;
    return names[opt - OPT_LOBBY];
}

const char* mu_slippi_menu_row_text(int row)
{
    MuLobbyMenuInfo m;
    char line[192];
    int opt = mu_slippi_menu_option(row), i;
    if (opt < OPT_LOBBY) return NULL;
    mu_lobby_menu(MU_LOBBY_OP_STATUS, NULL, &m);
    line[0] = 0;
    if (row == lobby_note_row && lobby_note[0] != 0) {
        snprintf(line, sizeof line, "%s", lobby_note);
    } else if ((opt == OPT_LOBBY_CREATE || opt == OPT_LOBBY_CODE) && !typing && m.state == MU_LOBBY_ST_STOPPED) {
        snprintf(line, sizeof line, "Lobby stopped. %s", m.message);
    } else {
        switch (opt) {
        case OPT_LOBBY:
            if (m.state == MU_LOBBY_ST_OPEN)
                snprintf(line, sizeof line, "Lobby %s is open, %d player%s.", m.code, m.players, m.players == 1 ? "" : "s");
            else if (m.state == MU_LOBBY_ST_OPENING)
                snprintf(line, sizeof line, "Opening lobby %s.", m.code);
            else
                snprintf(line, sizeof line, "Play with friends. Make a lobby or enter its code.");
            break;
        case OPT_LOBBY_CREATE:
            snprintf(line, sizeof line, "Make a lobby and give its code to your friends.");
            break;
        case OPT_LOBBY_CODE:
            if (typing) {
                char code[CODE_LENGTH + 1];
                for (i = 0; i < CODE_LENGTH; i++) code[i] = i <= typed_at ? lobby_alphabet[typed[i]] : '.';
                code[CODE_LENGTH] = 0;
                snprintf(line, sizeof line, "Code %s   Up, Down letter. A next, B back.", code);
            } else {
                snprintf(line, sizeof line, "Type the code of a lobby to join it.");
            }
            break;
        case OPT_LOBBY_ROOM:
            if (m.state == MU_LOBBY_ST_OPENING)
                snprintf(line, sizeof line, "Opening lobby %s. Please wait.", m.code);
            else if (!m.in_room)
                snprintf(line, sizeof line, "Lobby %s. Finding its room, please wait.", m.code);
            else
                snprintf(line, sizeof line, "Lobby %s, %d player%s. Go to its room.", m.code, m.players,
                         m.players == 1 ? "" : "s");
            break;
        case OPT_LOBBY_LEAVE:
            snprintf(line, sizeof line, "Leave lobby %s.", m.code);
            break;
        case OPT_SETTINGS:
            snprintf(line, sizeof line, "%sDelay, Slippi and CRT Recomp.",
                     slp.app_state == MU_SLP_APP_LOGGED_IN ? "" : "Log in to Slippi here. ");
            break;
        }
    }
    put_text(row_text, sizeof row_text, line);
    return row_text;
}

unsigned mu_slippi_menu_text_serial(void)
{
    return text_serial;
}

/* Each frame of the online menu: the hovered row's line, so the menu shows it again when it changes. */
static void lobby_text_update(void)
{
    static char last[128];
    static int last_row = -1;
    int row = mn_804A04F0.hovered_selection;
    const char* t = mu_slippi_menu_row_text(row);
    if (row != last_row || strcmp(t != NULL ? t : "", last) != 0) {
        last_row = row;
        snprintf(last, sizeof last, "%s", t != NULL ? t : "");
        text_serial++;
    }
}

int mu_slippi_app_state(void) { return slp.app_state; }
const char* mu_slippi_user_name(void) { return (const char*) user_name; }
const char* mu_slippi_user_code(void) { return (const char*) user_code; }

/* LoadMatchState: B3 into a Match State Response Buffer. */
static void parse_match_state(MuMatchState* m, const u8* r)
{
    int i;
    memcpy(m->raw, r, MSRB_SIZE);
    m->connection_state = r[0];
    m->local_ready = r[1];
    m->remote_ready = r[2];
    m->local_index = r[3];
    m->remote_index = r[4];
    m->rng_offset = be32(r + 5);
    m->delay_frames = r[9];
    m->user_chat_msg = r[10];
    m->opp_chat_msg = r[11];
    m->chat_player_index = r[12];
    m->user_rank = r[13];
    m->opp_rank = r[14];
    memcpy(m->local_name, r + 15, 31);
    for (i = 0; i < 4; i++) {
        memcpy(m->names[i], r + 46 + 31 * i, 31);
        memcpy(m->codes[i], r + 201 + 10 * i, 10);
        memcpy(m->uids[i], r + 241 + 29 * i, 29);
    }
    memcpy(m->opp_name, r + 170, 31);
    memcpy(m->error, r + 357, 241);
    memcpy(m->game_info, r + 598, 312);
    memcpy(m->match_id, r + 910, 51);
    m->alt_stage_mode = r[961];
}

int mu_slippi_load_match_state(MuMatchState* out)
{
    u8 msrb[MSRB_SIZE];
    unsigned int got = 0;
    int result;
    memset(msrb, 0, sizeof msrb);
    result = mu_slippi_cmd(CMD_GET_MATCH_STATE, NULL, 0, msrb, sizeof msrb, &got);
    parse_match_state(&last_match, msrb);
    if (out != NULL && out != &last_match) {
        *out = last_match;
    }
    return result != 0 || got < MSRB_MIN_SIZE ? -1 : 0;
}

const MuMatchState* mu_slippi_match_state(void)
{
    return &last_match;
}

/* Find Match Transfer Buffer: mode, 18 Shift-JIS bytes. FN_TX_FIND_MATCH first resets the game
 * prep data's game and tiebreak counters. */
int mu_slippi_code_capacity(void)
{
    u8 ask = 0x4B, code[10] = { 0 };
    unsigned int got = 0;
    if (mu_slippi_state()->mode != MU_SLP_MODE_DIRECT) return 8;
    if (mu_slippi_cmd(0xEF, &ask, 1, code, sizeof code, &got) == 0 && got == sizeof code && code[0]) return 32;
    return 8;
}

void mu_slippi_find_opponent_text(int mode, const unsigned char* code, unsigned int bytes)
{
    if (mode == MU_SLP_MODE_DIRECT && bytes > 18 && bytes <= 64) {
        u8 request[65] = { 0x6E };
        memcpy(request + 1, code, bytes);
        mu_slippi_cmd(0xEF, request, bytes + 1, NULL, 0, NULL);
    }
    mu_slippi_find_opponent(mode, code);
}

void mu_slippi_find_opponent(int mode, const unsigned char* code_sjis18)
{
    u8 b[19];
    mu_online_reset_game_index();
    memset(b, 0, sizeof b);
    b[0] = (u8) mode;
    if (code_sjis18 != NULL) {
        memcpy(b + 1, code_sjis18, 18);
    }
    mu_slippi_cmd(CMD_FIND_OPPONENT, b, sizeof b, NULL, 0, NULL);
}

/* Player Selections Transfer Buffer. */
void mu_slippi_set_selections(const MuSlippiSelections* s)
{
    u8 b[9];
    b[0] = s->team_id;
    b[1] = s->char_id;
    b[2] = s->char_color;
    b[3] = s->char_opt;
    b[4] = (u8) (s->stage_id >> 8);
    b[5] = (u8) s->stage_id;
    b[6] = s->stage_opt;
    b[7] = s->online_mode;
    b[8] = s->alt_stage_mode;
    mu_slippi_cmd(CMD_SET_MATCH_SELECTIONS, b, sizeof b, NULL, 0, NULL);
}

void mu_slippi_cleanup_connections(void)
{
    mu_slippi_cmd(CMD_CLEANUP_CONNECTIONS, NULL, 0, NULL, 0, NULL);
}

unsigned int mu_slippi_new_seed(void)
{
    u8 b[4] = { 0, 0, 0, 0 };
    mu_slippi_cmd(CMD_GET_NEW_SEED, NULL, 0, b, sizeof b, NULL);
    return be32(b);
}

/* The bridge expects two payload bytes for BB. */
/* The Slippi Online mode picked on the menu (0-4; 2 = Direct): Melee Maker exchanges builds only in
 * Direct (maker/platform/online_sync.c). */
int mu_slippi_selected_mode(void)
{
    return slp.mode;
}

void mu_slippi_send_chat(int message_id)
{
    u8 b[2];
    b[0] = (u8) message_id;
    b[1] = 0;
    mu_slippi_cmd(CMD_SEND_CHAT, b, sizeof b, NULL, 0, NULL);
}

/* AutoComplete FetchSuggestion: 8x3 input, length, index u32, scroll, mode; the reply is found,
 * 8x3 suggestion, length, index u32. */
int mu_slippi_code_suggestion(const MuCodeSuggestionReq* in, MuCodeSuggestion* out)
{
    u8 b[31], r[30];
    int result;
    memcpy(b, in->input, 24);
    b[24] = in->length;
    put32(b + 25, in->index);
    b[29] = in->scroll;
    b[30] = in->mode;
    memset(r, 0, sizeof r);
    result = mu_slippi_cmd(CMD_NAME_ENTRY_INDEX, b, sizeof b, r, sizeof r, NULL);
    if (out != NULL) {
        out->found = r[0];
        memcpy(out->text, r + 1, 24);
        out->length = r[25];
        out->index = be32(r + 26);
    }
    return result;
}

/* ---- scene predicates ---- */

int mu_slippi_in_online_mode(void)
{
    return mu_slippi_menus_enabled() && installed && gm_GetCurrentGameMode() == GM_HANYU_CSS;
}

int mu_slippi_online_state(void)
{
    return mu_slippi_in_online_mode() ? gm_GetCurrentSceneIndex() : -1;
}

int mu_slippi_on_online_css(void) { return mu_slippi_online_state() == MU_SLP_STATE_CSS; }
int mu_slippi_on_online_sss(void) { return mu_slippi_online_state() == MU_SLP_STATE_SSS; }
int mu_slippi_in_online_game(void) { return mu_slippi_online_state() == MU_SLP_STATE_VS; }
int mu_slippi_on_online_results(void) { return mu_slippi_online_state() == MU_SLP_STATE_RESULTS; }
int mu_slippi_on_online_splash(void) { return mu_slippi_online_state() == MU_SLP_STATE_SPLASH; }
int mu_slippi_zelda_is_sheik(void)
{
    /* Squad Strike too (player request, 1.0.20): its picks still record the exact kind, Zelda or Sheik,
     * that the icon and the selector chose. */
    return mu_slippi_menus_enabled() && zelda_sheik;
}
unsigned mu_slippi_online_load_count(void) { return online_loads; }

/* IncreaseTextHeap: the online CSS gets a 0x4800-byte text heap instead of 0x2400. */
int mu_slippi_css_text_heap(void)
{
    MuLobbyInfo lobby;
    /* A lobby room's select draws far more text than Slippi's online one (the doors' status windows and dims, the
     * stamps, the Game mode window's 14 texts): with 0x4800 opening the Game mode window ran the text heap out
     * (sislib "Memory Empty", the user's crash, 2026-12-20). The CPU TYPE window opens there too: its share more, as on
     * VS mode's below. */
    if (mu_lobby_info(&lobby)) {
        return 0xC000;
    }
    if (mu_slippi_on_online_css()) {
        return 0x4800;
    }
    return mu_phillip_menu_here() ? 0x6000 : 0;   /* VS mode's select: the CPU TYPE window (mu_cpu_type.inc) */
}

/* ---- helpers (Online/Static) ---- */

/* GetTeamCostumeIndex. */
unsigned char mu_slippi_team_costume(int team, int ckind)
{
    switch (team) {
    case 1:
        return gm_80169264((u8) ckind);
    case 3:
        return gm_80169290((u8) ckind);
    default:
        return gm_801692BC((u8) ckind);
    }
}

/* The app state's locks (Slippi's menu): Unranked/Direct/Teams/Party when signed in, else Log in
 * or Update. */
int mu_slippi_option_unlocked(int sel)
{
    int opt = mu_slippi_menu_option(sel);
    if (opt >= OPT_LOBBY) {
        switch (opt) {
        case OPT_LOBBY:
        case OPT_SETTINGS: return 1;
        case OPT_LOBBY_CREATE:
        case OPT_LOBBY_CODE: return !lobby_page_active;
        case OPT_LOBBY_ROOM:
        case OPT_LOBBY_LEAVE: return lobby_page_active;
        }
        return 0;
    }
    if (opt < 0) return 0;
    sel = opt;
    if ((opt == MU_SLP_OPT_LOGIN || opt == MU_SLP_OPT_LOGOUT) && mu_online_settings_on()) return 0;   /* in Settings now */
    switch (slp.app_state) {
    case MU_SLP_APP_LOGGED_IN:
        /* Slippi Ranked's row stays shut until our online work brings Ranked up (it would start
         * YouGame's set flow here). */
        return sel >= MU_SLP_MODE_UNRANKED && sel <= MU_SLP_MODE_PARTY;
    case MU_SLP_APP_UPDATE:
        return sel != MU_SLP_MODE_RANKED && sel != MU_SLP_MODE_UNRANKED &&
               sel != MU_SLP_MODE_DIRECT && sel != MU_SLP_MODE_TEAMS &&
               sel != MU_SLP_MODE_PARTY && sel != MU_SLP_OPT_LOGIN && sel != MU_SLP_OPT_LOGOUT;
    default:
        return sel != MU_SLP_MODE_RANKED && sel != MU_SLP_MODE_UNRANKED &&
               sel != MU_SLP_MODE_DIRECT && sel != MU_SLP_MODE_TEAMS &&
               sel != MU_SLP_MODE_PARTY && sel != MU_SLP_OPT_LOGOUT && sel != MU_SLP_OPT_UPDATE;
    }
}

/* The first open row from Unranked down. */
int mu_slippi_first_unlocked(void)
{
    int i;
    int count = mn_803EB6B0[MENU_KIND_8].selection_count;
    for (i = MU_SLP_MODE_UNRANKED; i < count; i++) {
        if (mn_80229938(MENU_KIND_8, i)) {
            break;
        }
    }
    return i < count ? i : 0;
}

/* ---- boot (boot.asm) and the main menu (Online/Menus/TitleMenu) ---- */

/* boot.asm: boot leaves straight to the main menu (no title, no opening movie), and the first
 * menu entry opens the online submenu. The Stadium transformation preloads are for the EXI
 * loader and have no native counterpart (disc reads are synchronous). */
unsigned char mu_slippi_boot_mode(unsigned char mode)
{
    if (!mu_slippi_menus_enabled()) {
        return mode;
    }
    boot_oneshot = 1;
    return GM_MENU;
}

/* OnMenuPrep, every main-menu entry: the online submenu table, the main menu's Online Play row, and
 * the app state (InitBuffers + FetchSlippiAppState). */
void mu_slippi_menu_prep(void)
{
    if (!mu_slippi_menus_enabled()) {
        return;
    }
    mu_slippi_fetch_app_state();
    lobby_page = 0;
    typing = 0;
    mu_mnmain_install_online_menu();
}

/* The jump-table entries OnMenuPrep and boot.asm replace: previous mode 8 (OnReturnFromOnline)
 * and, once after boot, previous mode GM_BOOT (OnFirstMenuLoad). Returns 1 when it set the menu. */
int mu_slippi_menu_enter(int previous_mode, unsigned char* menu_kind, unsigned char* hovered)
{
    if (!mu_slippi_menus_enabled()) {
        return 0;
    }
    /* Solo practice (shim/mu_practice.c): back from it, the lobby's screen again; or Training CE's event select. */
    switch (mu_practice_menu_enter()) {
    case 1:
        *menu_kind = MENU_KIND_8;
        *hovered = mn_80229938(MENU_KIND_8, LOBBY_ROW) ? LOBBY_ROW : (u8) mu_slippi_first_unlocked();
        lobby_screen_due = 1;
        return 1;
    case 2:
        *menu_kind = MENU_KIND_EVENT;
        *hovered = 0;
        return 1;
    default:
        break;
    }
    /* B on a lobby room's select (VS mode's, the room's): the player leaves the room and comes back to
     * the lobby, not VS mode's menu. */
    if ((previous_mode == GM_VS || (previous_mode == GM_EVENT && mu_lobby_event_left())) && mu_lobby_menu_available() &&
        mu_lobby_menu(MU_LOBBY_OP_BACK, NULL, NULL))
    {
        if (previous_mode == GM_EVENT) {
            mu_training_ce_set(0);
        }
        *menu_kind = MENU_KIND_8;
        *hovered = mn_80229938(MENU_KIND_8, LOBBY_ROW) ? LOBBY_ROW : (u8) mu_slippi_first_unlocked();
        lobby_screen_due = 1;
        OSReport("online menu: back from the lobby room's select\n");
        return 1;
    }
    if (previous_mode == GM_HANYU_CSS) {
        *menu_kind = MENU_KIND_8;
        *hovered = mn_80229938(MENU_KIND_8, slp.mode) ? slp.mode : (u8) mu_slippi_first_unlocked();
        return 1;
    }
    if (previous_mode == GM_BOOT && boot_oneshot) {
        boot_oneshot = 0;
        mu_slippi_fetch_app_state();
        /* Not signed in to Slippi and no mode asked for: the main menu, as the console boots,
         * rather than an Online page with nothing to play. */
        if (slp.app_state != MU_SLP_APP_LOGGED_IN && !mu_online_p2p_menus()) {
            OSReport("online menu: boot opens the main menu (not signed in to Slippi)\n");
            return 0;
        }
        *menu_kind = MENU_KIND_8;
        *hovered = (u8) mu_slippi_first_unlocked();
        if (mu_online_p2p_menus()) {
            mu_slippi_load_match_state(NULL);
            /* The session's players are already known: no choice of mode, straight to Direct's
             * character select. The row is only open when the host reports a signed-in state. */
            if (mn_80229938(MENU_KIND_8, MU_SLP_MODE_DIRECT)) {
                *hovered = MU_SLP_MODE_DIRECT;
                p2p_auto_direct = 1;
            } else {
                OSReport("[p2p] menus: Direct is locked (app state %d); staying on the online menu\n",
                         slp.app_state);
            }
        }
        return 1;
    }
    return 0;
}

/* OnMenuLoad, end of mnMain_Scene_OnEnter: the "Melee" voice on the first boot, then BA on every
 * entry. The title-screen user text is intentionally off in this build. */
void mu_slippi_main_menu_loaded(void)
{
    if (!mu_slippi_menus_enabled()) {
        return;
    }
    if (first_boot) {
        lbAudioAx_80026F2C(first_boot);
        lbAudioAx_8002702C(2, 8);
        lbAudioAx_80027168();
        lbAudioAx_80027648();
        lbAudioAx_800237A8(30005, 127, 64);
        first_boot = 0;
    }
    {
        /* Reason 3: this is the main menu's cleanup, so a search the player chose to keep while they
         * play goes on (the host decides; an older host reads it as the plain cleanup). */
        u8 menu = 3;
        mu_slippi_cmd(CMD_CLEANUP_CONNECTIONS, &menu, 1, NULL, 0, NULL);
    }
}

/* OnlineModeOptionSelected -> SwitchToOnlineMenu: open the online submenu from the main menu's Online Play
 * row and force the old menu to clear (AllowSwapToSameSubmenu). Runs from the main menu's think. */
void mu_slippi_switch_to_online_menu(void)
{
    mn_80229894(MENU_KIND_8, (u16) mu_slippi_first_unlocked(), 1);
    /* Slippi 3.7.0 (OnMenuPrep): without a think function the switch ends before the force. */
    if (mn_803EB6B0[MENU_KIND_8].think != NULL) {
        slp.force_clear = 1;
    }
}

/* AllowSwapToSameSubmenu: the menu clears when the kinds differ or the force flag is set; either
 * way the flag is consumed. */
int mu_slippi_menu_clear_check(int menus_differ)
{
    if (!mu_slippi_menus_enabled()) {
        return menus_differ;
    }
    if (menus_differ || slp.force_clear) {
        slp.force_clear = 0;
        return 1;
    }
    return 0;
}

static u8 confirm_port(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (gm_GetButtonsTriggered((u8) i) & PAD_CONFIRM) {
            return (u8) i;
        }
    }
    return 0;
}

/* These are the cached, mapped controller values used by mn_80229624, not PADRead.
 * repeat2 includes the initial edge. Keep its full 64 bits (PAD_ANY_* is above bit 31)
 * and list every port contributing the chosen direction, since slot 4 ORs all ports. */
static void log_online_highlight(int row, u64 direction, u64 input[4][3])
{
    char ports[640] = "input none", line[1024];
    unsigned used = 0;
    int i;
    for (i = 0; i < 4; ++i) {
        if (input[i][2] & direction) {
            used += snprintf(ports + used, sizeof ports - used,
                "%sport %d held 0x%04llx edge 0x%04llx repeat 0x%04llx (%s)",
                used ? "; " : "", i + 1, (unsigned long long) input[i][0],
                (unsigned long long) input[i][1], (unsigned long long) input[i][2],
                input[i][1] & direction ? "press" : "repeat");
        }
    }
    /* OSReport has a 512-byte buffer; four contributing ports must retain the suffix too. */
    snprintf(line, sizeof line,
        "online menu: row %d (option %d) highlighted; frame %u, %s; app state %d\n",
        row, mu_slippi_menu_option(row), VIGetRetraceCount(), ports, slp.app_state);
    mu_online_abi_log(line);
}

/* The online menu built again with the lobby's rows (page 1) or Slippi's (page 0), on `row`. Returns
 * after the switch: the calling think's object is gone then. */
static void lobby_show(int page, int row, int how)
{
    MuLobbyMenuInfo m;
    mu_lobby_menu(MU_LOBBY_OP_STATUS, NULL, &m);
    lobby_page = page;
    lobby_page_active = lobby_active(&m);
    typing = 0;
    lobby_note[0] = 0;
    lobby_note_row = -1;
    if (page) row = lobby_page_active ? OPT_LOBBY_ROOM - OPT_LOBBY_CREATE : 0;
    mu_mnmain_install_online_menu();
    slp.force_clear = 1;   /* AllowSwapToSameSubmenu: the same menu kind is built again */
    mn_80229894(MENU_KIND_8, (u16) row, how);
}

static void lobby_refuse(int row, const char* why)
{
    sfxBack();
    snprintf(lobby_note, sizeof lobby_note, "%s", why != NULL && why[0] != 0 ? why : "Not now.");
    lobby_note_row = row;
    OSReport("online menu: lobby: refused: %s\n", lobby_note);
}

static void lobby_move(u32 buttons)
{
    int steps = mu_slippi_menu_count(), count = mu_slippi_menu_count();
    if (buttons & MenuInput_Up) {
        sfxMove();
        do {
            mn_804A04F0.hovered_selection = mn_804A04F0.hovered_selection == 0 ? count - 1 : mn_804A04F0.hovered_selection - 1;
        } while (!mn_80229938(MENU_KIND_8, mn_804A04F0.hovered_selection) && --steps > 0);
    } else if (buttons & MenuInput_Down) {
        sfxMove();
        do {
            mn_804A04F0.hovered_selection = mn_804A04F0.hovered_selection == count - 1 ? 0 : mn_804A04F0.hovered_selection + 1;
        } while (!mn_80229938(MENU_KIND_8, mn_804A04F0.hovered_selection) && --steps > 0);
    }
}

/* Enter code: Up and Down change the letter, A (or Right) goes to the next one and joins after the last,
 * B (or Left) goes back a letter and leaves the typing from the first. */
static void code_think(u32 buttons, int row)
{
    const int n = (int) sizeof lobby_alphabet - 1;
    MuLobbyMenuInfo m;
    char code[CODE_LENGTH + 1];
    int i;
    if (buttons & MenuInput_Up) {
        typed[typed_at] = (typed[typed_at] + 1) % n;
        sfxMove();
    } else if (buttons & MenuInput_Down) {
        typed[typed_at] = (typed[typed_at] + n - 1) % n;
        sfxMove();
    } else if (buttons & (MenuInput_Confirm | MenuInput_Right)) {
        if (typed_at < CODE_LENGTH - 1) {
            typed_at++;
            sfxMove();
        } else if (buttons & MenuInput_Confirm) {
            for (i = 0; i < CODE_LENGTH; i++) code[i] = lobby_alphabet[typed[i]];
            code[CODE_LENGTH] = 0;
            typing = 0;
            if (mu_lobby_menu(MU_LOBBY_OP_JOIN, code, &m)) {
                sfxForward();
                OSReport("online menu: lobby: join %s\n", code);
            } else {
                lobby_refuse(row, m.message);
            }
        }
    } else if (buttons & (MenuInput_Back | MenuInput_Left)) {
        if (typed_at > 0) {
            typed_at--;
            sfxMove();
        } else if (buttons & MenuInput_Back) {
            typing = 0;
            sfxBack();
        }
    }
}

/* The game mode of the room's select: VS mode's, or for a room of a Training CE event that event's. */
static int lobby_room_mode(void)
{
    MuLobbyInfo info;
    if (!mu_lobby_info(&info) || info.event < 0) {
        return GM_VS;
    }
    mu_training_ce_set(1);
    mu_tmce_boot();
    mu_tmce_set_event_page(info.event / 100);
    gm_801BEB74(info.event % 100);
    if (info.hand_port >= 0 && info.hand_port < 4) {
        gm_801677E8(info.hand_port);
    }
    return GM_EVENT;
}

/* The lobby's page of the online menu. */
static void lobby_think(u32 buttons, int accepts_input)
{
    MuLobbyMenuInfo m;
    int row = mn_804A04F0.hovered_selection;
    mn_804A04F0.buttons = buttons;
    mu_lobby_menu(MU_LOBBY_OP_STATUS, NULL, &m);
    if (row != lobby_note_row) {
        lobby_note[0] = 0;
        lobby_note_row = -1;
    }
    /* The rows follow the lobby: one opened, or it closed (left, or it stopped). */
    if (accepts_input && !typing && lobby_active(&m) != lobby_page_active) {
        OSReport("online menu: lobby %s; its rows change\n", lobby_active(&m) ? "open" : "closed");
        lobby_show(1, 0, 1);
        return;
    }
    if (typing) {
        code_think(buttons, row);
    } else if (buttons & MenuInput_Confirm) {
        switch (mu_slippi_menu_option(row)) {
        case OPT_LOBBY_CREATE:
            if (mu_lobby_menu(MU_LOBBY_OP_CREATE, NULL, &m)) {
                sfxForward();
                OSReport("online menu: lobby: create\n");
            } else {
                lobby_refuse(row, m.message);
            }
            break;
        case OPT_LOBBY_CODE:
            if (!m.signed_in) {
                lobby_refuse(row, mu_online_settings_on() ? "Sign in to YouGame in Settings, CRT Recomp first."
                                                  : "Sign in to YouGame first. Settings, Online, YouGame.");
                break;
            }
            sfxForward();
            typing = 1;
            typed_at = 0;
            memset(typed, 0, sizeof typed);
            break;
        case OPT_LOBBY_ROOM:
            if (m.state == MU_LOBBY_ST_OPEN && m.in_room) {
                MenuExitData* data;
                sfxForward();
                mn_804D6BC8.cooldown = 5;
                mn_804A04F0.entering_menu = 1;
                OSReport("online menu: lobby %s: to the room's select\n", m.code);
                data = gm_GetCurrentSceneExitData();
                data->pending_mode = lobby_room_mode();
                gm_801A4B60();
            } else {
                sfxBack();
            }
            break;
        case OPT_LOBBY_LEAVE:
            sfxBack();
            OSReport("online menu: lobby %s: leave\n", m.code);
            mu_lobby_menu(MU_LOBBY_OP_LEAVE, NULL, NULL);
            break;
        }
    } else if (buttons & MenuInput_Back) {
        sfxBack();
        mn_804A04F0.entering_menu = 0;
        lobby_show(0, LOBBY_ROW, 3);
        return;
    } else {
        lobby_move(buttons);
    }
    lobby_text_update();
}

/* OnMenuPrep FN_OnlineSubmenuThink (ported from the regular-match think). The logout dialog is
 * unreachable: Log out is locked in every app state of this build. */
void mu_slippi_online_menu_think(HSD_GObj* gp)
{
    u32 buttons;
    u64 input[4][3], direction = 0;
    int port;
    MenuExitData* data;
    int auto_direct = 0;
    int selected_row, selected_option, steps;
    /* The menu takes no input while its entry cooldown runs (mn_80229624 answers 0 and counts it
     * down), so the frame it reaches 0 is the first one a player's own press could confirm on. */
    int accepts_input = mn_804D6BC8.cooldown == 0;

    /* The getters only read controller_map; mn_80229624 reads the OR of this same snapshot. */
    for (port = 0; port < 4; ++port) {
        input[port][0] = gm_GetButtonsPressed((u8) port);
        input[port][1] = gm_GetButtonsTriggered((u8) port);
        input[port][2] = gm_801A36C0((u8) port);
    }
    buttons = mn_80229624(4);
    if (p2p_auto_direct && accepts_input) {
        /* Once per run: confirm Direct as a press on this frame would, whatever the pads hold. */
        p2p_auto_direct = 0;
        if (mu_online_p2p_menus() && mn_804A04F0.cur_menu == MENU_KIND_8 &&
            mn_80229938(MENU_KIND_8, MU_SLP_MODE_DIRECT))
        {
            auto_direct = 1;
            mn_804A04F0.hovered_selection = MU_SLP_MODE_DIRECT;
            buttons = MenuInput_Confirm;
            OSReport("[p2p] menus: entering the Direct character select (pad port %d)\n",
                     mu_online_p2p_port());
        }
    }
    mu_lobby_tags_frame();   /* the profile maker's Tag: this save's names */
    /* Back from the lobby room's select: the lobby's screen again (or, without an in-game menu, the
     * lobby's rows on this menu). */
    if (lobby_screen_due && accepts_input) {
        lobby_screen_due = 0;
        if (mn_804A04F0.cur_menu == MENU_KIND_8 && mu_lobby_menu_available()) {
            if (mu_port_rows_enabled()) {
                mn_804D6BC8.cooldown = 5;
                OSReport("online menu: the lobby's screen (back from the room)\n");
                mu_port_rows_open("lobby");
                return;
            }
            mn_804A04F0.entering_menu = 1;
            lobby_show(1, 0, 1);
            return;
        }
    }
    /* The lobby's screen (the in-game menu's "lobby" page) sent the player into their room: VS mode's
     * select, which follows the room. */
    if (accepts_input && mu_lobby_menu_available() && mu_lobby_menu(MU_LOBBY_OP_GO, NULL, NULL)) {
        sfxForward();
        lobby_page = 0;
        mn_804D6BC8.cooldown = 5;
        mn_804A04F0.entering_menu = 1;
        OSReport("online menu: lobby: to the room's select (from the lobby's screen)\n");
        data = gm_GetCurrentSceneExitData();
        data->pending_mode = lobby_room_mode();
        gm_801A4B60();
        return;
    }
    /* The practice buttons on the lobby's screen: Training CE, the lobby still open (shim/mu_practice.c). */
    if (accepts_input && mu_lobby_menu_available() && mu_practice_go()) {
        lobby_page = 0;
        mn_804D6BC8.cooldown = 5;
        mn_804A04F0.entering_menu = 1;
        data = gm_GetCurrentSceneExitData();
        data->pending_mode = mu_practice_mode();
        gm_801A4B60();
        return;
    }
    if (lobby_page) {
        lobby_think(buttons, accepts_input);
        return;
    }
    /* Log the option actually pressed. */
    selected_row = mn_804A04F0.hovered_selection;
    selected_option = mu_slippi_menu_option(selected_row);
    mn_804A04F0.buttons = buttons;
    if (buttons & MenuInput_Confirm) {
        int sel = mn_804A04F0.hovered_selection;
        int act = mu_slippi_menu_option(sel);
        if (act == OPT_LOBBY) {
            sfxForward();
            if (mu_port_rows_enabled()) {
                /* The lobby's screens: the in-game menu's "lobby" page over this menu (lobby_screen.cpp). */
                mn_804D6BC8.cooldown = 5;
                /* Whoever pressed it plays the lobby, whatever port they are in, as the modes below do it. (Back from
                 * a room or from solo practice the page is plain "lobby": the player stays the same.) */
                {
                    char page[] = "lobby@0";
                    const u8 port = confirm_port();
                    page[6] = (char) ('0' + port);
                    gm_801677E8((s8) port);
                    OSReport("online menu: row %d: the lobby's screen (port %d)\n", sel, port + 1);
                    mu_port_rows_open(page);
                }
                return;
            }
            /* No in-game menu this session: the lobby's rows on this menu, as before. */
            mn_804A04F0.entering_menu = 1;
            OSReport("online menu: row %d: the lobby's page\n", sel);
            lobby_show(1, 0, 1);
            return;
        }
        if (act == OPT_SETTINGS) {
            sfxForward();
            if (mu_online_settings_open(1)) {
                HSD_GObjFree(gp);
            }
            return;
        }
        /* Slippi Ranked is not up in this build yet (see mu_slippi_option_unlocked). */
        if (act == MU_SLP_MODE_RANKED) {
            mn_804D6BC8.cooldown = 5;
            sfxBack();
            OSReport("online menu: row %d refused: Slippi Ranked is not in this build yet\n", sel);
            return;
        }
        mn_804D6BC8.cooldown = 5;
        mn_804A04F0.entering_menu = 1;
        gm_801677E8(auto_direct ? (s8) mu_online_p2p_port() : (s8) confirm_port());
        switch (act) {
        case MU_SLP_MODE_UNRANKED:
        case MU_SLP_MODE_DIRECT:
        case MU_SLP_MODE_TEAMS:
        case MU_SLP_MODE_PARTY:
            slp.mode = (u8) act;
            if (mu_online_p2p_menus()) {
                /* No game was played yet: neither winner nor loser. The character select gives the
                 * first game's stage pick to one player once the two are connected and their
                 * slots are known (mu_slippi_css.c). */
                slp.is_winner = MU_SLP_WINNER_NULL;
                slp.chose_stage = 0;
            }
            sfxForward();
            data = gm_GetCurrentSceneExitData();
            data->pending_mode = GM_HANYU_CSS;
            gm_801A4B60();
            break;
        case MU_SLP_OPT_LOGIN:
            sfxForward();
            mu_slippi_cmd(CMD_OPEN_LOGIN, NULL, 0, NULL, 0, NULL);
            break;
        case MU_SLP_OPT_UPDATE:
            sfxForward();
            mu_slippi_cmd(CMD_UPDATE_APP, NULL, 0, NULL, 0, NULL);
            break;
        }
    } else if (buttons & MenuInput_Back) {
        sfxBack();
        mn_804A04F0.entering_menu = 0;
        mn_80229894(MENU_KIND_MAIN, SEL_MAIN_ONLINE, 3);
    } else if (buttons & MenuInput_Up) {
        steps = mu_slippi_menu_count();
        direction = PAD_ANY_UP;
        sfxMove();
        do {
            if (mn_804A04F0.hovered_selection == 0) {
                mn_804A04F0.hovered_selection = mu_slippi_menu_count() - 1;
            } else {
                mn_804A04F0.hovered_selection--;
            }
        } while (!mn_80229938(MENU_KIND_8, mn_804A04F0.hovered_selection) && --steps > 0);
    } else if (buttons & MenuInput_Down) {
        steps = mu_slippi_menu_count();
        direction = PAD_ANY_DOWN;
        sfxMove();
        do {
            if (mn_804A04F0.hovered_selection == mu_slippi_menu_count() - 1) {
                mn_804A04F0.hovered_selection = 0;
            } else {
                mn_804A04F0.hovered_selection++;
            }
        } while (!mn_80229938(MENU_KIND_8, mn_804A04F0.hovered_selection) && --steps > 0);
    }
    /* One melee.log line per highlighted row and per select, so a menu walk is provable from the log. */
    {
        static int logged_row = -1;
        int row = mn_804A04F0.hovered_selection;
        if (!accepts_input) logged_row = -1;
        else if (row != logged_row) {
            log_online_highlight(row, direction, input);
            logged_row = row;
        }
        if (accepts_input && (buttons & MenuInput_Confirm))
            OSReport("online menu: row %d (option %d) selected\n", selected_row, selected_option);
    }
    lobby_text_update();
}

/* ---- the online major (Slippi Online Scene/main.asm) ----
 * GM_HANYU_CSS (unused in retail) becomes the online mode: states 0 CSS, 1 SSS, 2 VS, 3 Results,
 * 4 Splash. Slippi writes the raw next-state byte (id + 1); gm_SetNextGameModeStateId(id) is the
 * same write. State 5 reserves GameSetup callbacks for track A. Ranked stays hidden. */

static CSSData online_css_data;   /* Slippi reuses the event CSS buffer; the choice is saved in vs.unk_530 */

/* SplashSceneInit: the negotiated match into the VS mode data (AdjustNullCharID is a no-op). */
void mu_slippi_splash_init(void)
{
    mu_slippi_load_match_state(NULL);
    mu_replay_apply_game_info(&gmVsMelee_GetVsData()->start, last_match.game_info);
}

/* MajorSceneLoad. */
static void online_on_load(void)
{
    mu_ranked_set_reset();
    gmMainLib_804D3EE0->vs.unk_530.x6 = gm_801677F0();   /* the 1P port for the event CSS slot */
    zelda_sheik = 1;   /* the Zelda icon picks Sheik, Squad Strike included; the Zelda/Sheik selector picks Zelda */
    online_loads++;
}

/* MajorSceneUnload. */
static void online_on_unload(void)
{
    mu_ranked_practice_control(MU_YG_PRACTICE_STOP);
    mu_ranked_update_reset(); // leaving the online major abandons any unfinished set
    mu_ranked_set_reset();
    zelda_sheik = 0;
}

/* CSSScenePrep: event-style CSS with the saved choice, then clear the preload cache. */
static void css_prep(GameModeState* state)
{
    struct EventData* ev = &gmMainLib_804D3EE0->vs.unk_530;
    CSSData* css = gm_GetGameModeStateEnterData(state);
    gm_801B06B0(css, 0xE, ev->x2, 0, ev->x3, ev->nametag, 0, ev->x6);
    lbDvd_SetupVsPreloadCache();
}

/* CSSSceneDecide (runs the event CSS decide first to save the choice). */
static void css_decide(GameModeState* state)
{
    struct EventData* ev = &gmMainLib_804D3EE0->vs.unk_530;
    CSSData* css = gm_GetGameModeStateExitData(state);

    /* Record the guest's exit request before the main-menu load sends BA.
     * A cleanup line after returning to the menu does not explain the CSS exit. */
    OSReport("slippi CSS: exit mode %u request %u connection %u\n",
             (unsigned) slp.mode, (unsigned) css->pending_scene_change,
             (unsigned) last_match.connection_state);
    /* gmevent.c onExitCss */
    if (css->pending_scene_change == 2) {
        gm_ChangeGameModeAfterCurrentScene(GM_MENU);
        return;
    }
    gm_801B0730(css, &ev->x2, NULL, &ev->x3, &ev->nametag, NULL);
    ev->x8 = -1;
    ev->x9 = -1;
    ev->xA = -1;

    switch (slp.mode) {
    case MU_SLP_MODE_RANKED:
        /* asm Online/Slippi Online Scene/main.asm:420-447. */
        mu_ranked_set_reset();
        gm_SetNextGameModeStateId(MU_SLP_STATE_GAME_SETUP);
        return;
    case MU_SLP_MODE_DIRECT:
    case MU_SLP_MODE_TEAMS:
        /* The first match and the last winner go to the splash; the loser picks the stage unless
         * it already did. Any other value stalls on the console. */
        OSReport("online css: is_winner %d, chose_stage %d\n", (int) slp.is_winner, (int) slp.chose_stage);
        if (slp.is_winner == MU_SLP_WINNER_LOST && slp.chose_stage == 0) {
            gm_SetNextGameModeStateId(MU_SLP_STATE_SSS);
            return;
        }
        break;
    default:
        /* Unranked and Party. */
        break;
    }
    mu_slippi_splash_init();
    gm_SetNextGameModeStateId(MU_SLP_STATE_SPLASH);
}

/* SSSScenePrep: the vanilla VS-mode SSS prep. */
static void sss_prep(GameModeState* state)
{
    gmVsMelee_EnterSss(state, gmVsMelee_GetVsData());
}

/* SSSSceneDecide. */
static void sss_decide(GameModeState* state)
{
    SSSData* sss = gm_GetGameModeStateExitData(state);
    if (!sss->start_game) {
        gm_SetNextGameModeStateId(MU_SLP_STATE_CSS);
        return;
    }
    slp.chose_stage = 1;
    mu_slippi_load_match_state(NULL);
    if (last_match.local_ready == last_match.remote_ready) {
        mu_slippi_splash_init();
        gm_SetNextGameModeStateId(MU_SLP_STATE_SPLASH);
    } else {
        gm_SetNextGameModeStateId(MU_SLP_STATE_CSS);
    }
}

/* VS ScenePrep (vanilla 801b1588), then InitOnlinePlay arms the scene as an online match. */
static void vs_prep(GameModeState* state)
{
    gmVsMelee_EnterVs(state, gmVsMelee_GetVsData(), NULL, NULL);
    if (!mu_ranked_setup_cpu()) mu_online_arm(slp.mode, gm_801677F0());
    else if (mu_ranked_set()->tiebreak_num && mu_ranked_set()->last_end_mode != 7) {
        gmVsMelee_StartData.rules.time_limit = 180;
        gmVsMelee_StartData.players[0].stocks = gmVsMelee_StartData.players[1].stocks = 1;
    }
}

/* CheckIfWonLastGame. */
static int won_last_game(int slot)
{
    MatchEnd* me = &gmVsMelee_VsExitInfo.match_end;
    struct MatchPlayerData* p = &me->player_standings[slot];

    if (me->outcome == 0) {
        return 0;
    }
    if (gm_GetStartMeleeRules()->is_teams != me->is_teams) {
        return 0;
    }
    if (p->pkind == Gm_PKind_NA) {
        return 0;
    }
    if (me->outcome == 7) {   /* LRA-Start: byte 0 is the player who pressed it */
        int lras = (int) (me->x0 >> 24);
        if (me->is_teams == 1) {
            if (lras >= GM_MAX_PLAYERS) {
                return 1;
            }
            return me->player_standings[lras].team != p->team;
        }
        return lras != slot;
    }
    if (me->is_teams == 1) {
        return fn_801654A0(me) == p->team;
    }
    return p->is_big_loser == 0;
}

/* VSSceneDecide (runs the vanilla VS decide first). */
static void vs_decide(GameModeState* state)
{
    MatchExitInfo* mei;
    MatchEnd* me = &gmVsMelee_VsExitInfo.match_end;
    int next = MU_SLP_STATE_CSS;
    int local;
    ssize_t i;

    /* gmvsmode.c onExitVs */
    gmVsMelee_ExitVs(state, gmVsMode_State_Results, gmVsMode_State_SuddenDeath);
    mei = gm_GetGameModeStateExitData(state);
    for (i = 0; i < GM_MAX_PLAYERS; i++) {
        if (mei->match_end.player_standings[i].pkind != Gm_PKind_NA) {
            gm_80162A98(mei->match_end.player_standings[i].x20);
            gm_RecordSelfDestructs(mei->match_end.player_standings[i].self_destructs);
            gm_80162A4C(mei->match_end.player_standings[i].x44);
        }
    }

    mu_slippi_load_match_state(NULL);
    local = last_match.local_index & 3;
    slp.game_local_index = (u8) local;   /* StaticData: read by the Party results screen */

    if (slp.mode == MU_SLP_MODE_PARTY) {
        /* Someone who chose to leave (Slippi 3.7.0) goes straight back to the CSS. */
        if (!mu_online_is_leaving()) {
            next = MU_SLP_STATE_RESULTS;
        }
        mu_slippi_cleanup_connections();   /* always disconnect after Party */
    }
    if (slp.mode == MU_SLP_MODE_RANKED) {
        int result;
        /* CPU hook plays an ordinary local VS game; online results are captured
         * by report_game while LGL/stocks/percent still exist. */
        if (mu_ranked_setup_cpu()) {
            int w0 = won_last_game(0), w1 = won_last_game(1);
            mu_ranked_setup_game_result(w0 != w1 ? (w0 ? 0 : 1) : -1, me->outcome, 0);
        }
        /* The stage the game ran, from its own VS data (the same game_info + 0xE): a failed
         * post-game read zeroes last_match, and the stage enters the set's DSR history. */
        result = mu_ranked_setup_finish_game(
            last_match.connection_state == MU_SLP_MM_CONNECTION_SUCCESS,
            gmVsMelee_GetVsData()->start.rules.stkind);
        /* asm main.asm:617-741: only conclusive games score; a tie reuses cur_game. */
        if (result == MU_SETUP_NEXT_GAME || result == MU_SETUP_TIEBREAK) {
            next = MU_SLP_STATE_GAME_SETUP;
        } else {
            u8 end_mode = result == MU_SETUP_SET_OVER ? 0 : 1;
            if (result == MU_SETUP_SET_OVER && mu_ranked_practice()) {
                const MuRankedSet* set = mu_ranked_set();
                mu_ranked_practice_control(set->score[0] > set->score[1] ?
                                          MU_YG_PRACTICE_WIN : MU_YG_PRACTICE_LOSS);
            }
            mu_slippi_cmd(0xC2, &end_mode, 1, NULL, 0, NULL);
            mu_slippi_cleanup_connections();
        }
    }
    gm_SetNextGameModeStateId((u8) next);

    slp.is_winner = (s8) won_last_game(local);
    if (slp.mode == MU_SLP_MODE_TEAMS) {
        /* Port 0 always picks the stage. */
        slp.is_winner = local != 0 ? 1 : 0;
    } else {
        int winners = 0;
        for (i = 0; i < 4; i++) {
            winners += won_last_game((int) i) != 0;
        }
        if (winners != 1) {
            slp.is_winner = MU_SLP_WINNER_LOST;   /* a draw: both pick */
        }
    }

    /* The gold winner text: fake who LRA-started (byte 0) and player 1's loser flag. Not for
     * Party (its results screen breaks); forced off in Teams and Ranked. */
    if (slp.mode != MU_SLP_MODE_PARTY) {
        u32 who = won_last_game(local) ? 1 : 0;
        me->x0 = (me->x0 & 0x00FFFFFFu) | (who << 24);
        me->player_standings[0].is_big_loser = who ? 0 : 1;
        if (slp.mode == MU_SLP_MODE_TEAMS || slp.mode == MU_SLP_MODE_RANKED) {
            me->outcome = 0;
        }
    }

    slp.chose_stage = 0;
    /* A new seed, so both games do not random the same character after a match. */
    *HSD_RandSeedPtr = mu_slippi_new_seed();
}

/* Results: the vanilla VS-mode results prep and decide (back to CSS, state 0). */
static void results_prep(GameModeState* state)
{
    gmVsMelee_EnterResults(state);
}

static void results_decide(GameModeState* state)
{
    gmVsMelee_ExitResults(state, gmVsMelee_GetVsData(), MU_SLP_STATE_CSS);
    if (!gm_WasMatchCanceled(gmVsMelee_ResultsEnterData.match_end.outcome)) {
        gm_801623A4(&gmVsMelee_ResultsEnterData.match_end);
    }
}

/* The Classic splash's enter data, as bytes (gmclassic.c gmClassicIntroData: two s32, then u8s
 * at the console offsets). */
typedef struct MuSplashData {
    s32 x00;   /* pvp type (Slippi writes the low byte of the big-endian word) */
    s32 x04;   /* event mode */
    u8 b[0x18];
} MuSplashData;
/* Classic's intro buffer is the first part of gmClassic_rt natively (gm/gmclassic.c). */
extern unsigned char gmClassic_rt[];
#define gmClassicIntroDataBuffer (*(MuSplashData*) gmClassic_rt)

/* The cache has eight entries; a match uses four. Clear old seats so a later
 * smaller game cannot retain a fighter's files, then preload every active port. */
static void preload_match_fighters(struct GameCache* cache, const StartMeleeData* start)
{
    int i;
    for (i = 0; i < 8; ++i) cache->entries[i].char_id = ChKind_None;
    for (i = 0; i < 4; ++i) {
        int kind;
        if (start->players[i].slot_type >= 3) continue;
        kind = start->players[i].ckind;
        if (kind < 0 || kind >= ChKind_None) continue;
        cache->entries[i].char_id = kind;
        cache->entries[i].color = start->players[i].color;
    }
}

/* SplashScenePrep. */
static void splash_prep(GameModeState* state)
{
    static const u8 layout[16] = { 0x01, 0x78, 0x01, 0x01, 0x01, 0xFF, 0x21, 0x21,
                                   0xFF, 0x21, 0x21, 0xEE, 0x00, 0x00, 0xEE, 0x00 };
    StartMeleeData* start = &gmVsMelee_GetVsData()->start;
    MuSplashData* sp = &gmClassicIntroDataBuffer;
    u8* d = (u8*) sp;    /* console offsets from the start of the struct */
    PreloadedGameModeState* cache;
    const u8* gi;
    int i, is_teams, local, local_team, left = 0, right = 0;
    u64 mask = 0;
    (void) state;

    mu_slippi_load_match_state(NULL);
    gi = last_match.game_info;

    /* Any team match: the costume follows the team, as in the match. */
    if (slp.mode == MU_SLP_MODE_TEAMS || gi[8]) {
        for (i = 0; i < 4; i++) {
            start->players[i].color =
                mu_slippi_team_costume(start->players[i].team + 1, start->players[i].ckind);
        }
    }

    memcpy(d + 8, layout, sizeof layout);
    sp->x04 = 0;
    sp->x00 = 0;
    is_teams = gi[8];
    d[0x0A] = 2;
    d[0x0E] = 1;
    d[0x0F] = 1;
    d[0x11] = 1;
    d[0x12] = 1;
    d[0x14] = 1;
    d[0x15] = 1;
    d[0x17] = 1;
    sp->x00 = is_teams;   /* the announcer says "Team ..." */

    local = last_match.local_index;
    /* The splash has three places a side: this player (and its team) on the left, the others on the right. */
    local_team = gi[0x60 + 0x24 * (local % 4) + 9];
    for (i = 0; i < 4; i++) {
        PlayerInitData* p = &start->players[i];
        int go_left;
        u8 ckind;
        if (p->slot_type >= 3) {
            continue;
        }
        go_left = i == local || (is_teams && p->team == local_team);
        if ((go_left && left >= 3) || (!go_left && right >= 3)) {
            continue;
        }
        /* The splash poses each fighter with its Classic intro motion (IrAls.dat), which has the
         * retail characters only. A character id past the game's own from the network leaves the place
         * empty (0x21, as an unused place); the name call and the match keep it. */
        ckind = p->ckind <= 0x21 ? (u8) p->ckind : 0x21;
        if (go_left) {
            d[0x0D + left] = ckind;
            d[0x13 + left] = p->color;
            left++;
        } else {
            d[0x10 + right] = ckind;
            d[0x16 + right] = p->color;
            right++;
        }
    }
    d[0x0B] = (u8) left;
    d[0x0C] = (u8) right;
    /* A side with no player keeps the layout's 0xFF in its first place, and a player whose
     * character is unset reads as -1: the splash built a fighter of kind -1 for it and stopped the
     * game (a player's 0.9.56 report, 136,000 frames into an online session). Anything that is not a
     * character is an empty place (0x21), which the splash skips. */
    for (i = 0; i < 3; i++) {
        if (d[0x0D + i] > 0x21 || d[0x10 + i] > 0x21) {
            OSReport("online splash: place %d holds no character (%d, %d); left empty\n", i,
                     (int) d[0x0D + i], (int) d[0x10 + i]);
        }
        if (d[0x0D + i] > 0x21) d[0x0D + i] = 0x21;
        if (d[0x10 + i] > 0x21) d[0x10 + i] = 0x21;
    }

    /* Every active fighter must have its animation preloaded. */
    cache = lbDvd_GetPreloadCacheScene();
    preload_match_fighters(&cache->game_cache, start);
    cache->game_cache.stkind = start->rules.stkind;
    lbDvd_80018254();
    lbDvd_80018C2C(199);
    /* Animation files are requested with flag 8, which 199 does not include. The
     * opponents' fighters are first queued on this splash, so their archives have to
     * finish here. Otherwise the match loads them into the small fallback heap
     * and stops before frame 1. */
    lbDvd_80018C2C(8);
    lbDvd_80017700(4);

    /* The fighters' and the stage's sound banks. */
    lbAudioAx_80026F2C(0x1C);
    for (i = 0; i < 4; i++) {
        if (start->players[i].ckind != FIGHTER_NUM) {
            mask |= lbAudioAx_80026E84((CharacterKind) start->players[i].ckind);
        }
    }
    mask |= lbAudioAx_80026EBC((StKind) start->rules.stkind);
    lbAudioAx_8002702C(4, mask);
    lbAudioAx_80027168();
}

/* SplashSceneDecide: on to VS. */
static void splash_decide(GameModeState* state)
{
    (void) state;
    /* Tests: this direct match as a Training CE event (MELEE_TEST_ONLINE_EVENT). */
    if (mu_test_getenv("MELEE_TEST_ONLINE_EVENT") != NULL) {
        const int mode = mu_ev_online_test(&gmVsMelee_GetVsData()->start);
        if (mode != 0) {
            mu_online_arm(slp.mode, gm_801677F0());
            gm_ChangeGameModeAfterCurrentScene(mode);
            return;
        }
    }
    if (mu_test_getenv("MELEE_TEST_CONTEST") != NULL) {   /* and as a contest */
        const int mode = mu_contest_test_online(&gmVsMelee_GetVsData()->start);
        if (mode != 0) {
            mu_online_arm(slp.mode, gm_801677F0());
            gm_ChangeGameModeAfterCurrentScene(mode);
            return;
        }
    }
    gm_SetNextGameModeStateId(MU_SLP_STATE_VS);
}

extern UNK_T gmClassic_804D68D0;

/* asm main.asm:1360-1434: invalidate character preloads except on replay. */
static void setup_prep(GameModeState* state)
{
    (void)state;
    if (!mu_ranked_set()->tiebreak_num) lbDvd_SetupVsPreloadCache();
}
static void setup_decide(GameModeState* state)
{
    (void)state;
    if (mu_slippi_load_match_state(NULL) ||
        last_match.connection_state != MU_SLP_MM_CONNECTION_SUCCESS ||
        mu_ranked_setup_model()->status != MU_SETUP_COMPLETE) {
        u8 end_mode = 1;
        mu_online_abi_log("ranked setup: left before both seats finished it");
        mu_slippi_cmd(0xC2, &end_mode, 1, NULL, 0, NULL);
        gm_SetNextGameModeStateId(MU_SLP_STATE_CSS);
        return;
    }
    mu_slippi_splash_init();
    gm_SetNextGameModeStateId(mu_ranked_set()->tiebreak_num ? MU_SLP_STATE_VS : MU_SLP_STATE_SPLASH);
}

static GameModeState online_states[] = {
    { MU_SLP_STATE_CSS, lbDvdPreload_3, 0, css_prep, css_decide,
      { GS_CSS, &online_css_data, &online_css_data } },
    { MU_SLP_STATE_SSS, lbDvdPreload_3, 0, sss_prep, sss_decide,
      { GS_SSS, &gmVsMelee_SssData, &gmVsMelee_SssData } },
    { MU_SLP_STATE_VS, lbDvdPreload_3, 0, vs_prep, vs_decide,
      { GS_VS, &gmVsMelee_StartData, &gmVsMelee_VsExitInfo } },
    { MU_SLP_STATE_RESULTS, lbDvdPreload_3, 0, results_prep, results_decide,
      { GS_RESULTS, &gmVsMelee_ResultsEnterData, NULL } },
    { MU_SLP_STATE_SPLASH, lbDvdPreload_3, 0, splash_prep, splash_decide,
      { GS_INTRO_EASY, &gmClassicIntroDataBuffer, &gmClassic_804D68D0 } },
    /* Ranked game prep: rules/transport, then A2 screen callbacks. */
    { MU_SLP_STATE_GAME_SETUP, lbDvdPreload_3, 0, setup_prep, setup_decide,
      { GS_SLIPPI_GAME_SETUP, NULL, NULL } },
    { GM_GAMEMODESTATE_TERMINATE },
};
/* MELEE_TEST_RANKED_SETUP=1|2 (tests only, through the host's test variables; the host opens the online
 * major at retrace 60): the online major is the Ranked setup screen alone, with stand-in players, ranks and
 * Slippi's v1 rules, no network and no steps taken, so a hidden run can capture it. 1: "Hero" on the left
 * and a 30-character name on the right; 2: the other way round; 3: no names or codes (a measuring baseline). */
static int ranked_setup_test(void)
{
    static int test = -1;
    if (test < 0) {
        const char* v = mu_test_getenv("MELEE_TEST_RANKED_SETUP");
        test = v && *v >= '1' && *v <= '3' ? *v - '0' : 0;
    }
    return test;
}
static int ranked_setup_test_begin(MuRankedSetupModel* model, MuRankedSet* set)
{
    static const MuRankedPolicy v1 = { 1, 1, {2, 28, 8, 32, 31}, {2, 28, 8, 31, 32, 3}, {0, 1, 0}, {1, 2, 1},
        {0, 1}, {0, 1, 0, 1}, 1, 1, 1, {25, 25}, {30, 30, 10}, {30, 30, 45, 45}, 3, 15 };
    static const char* const names[2] = { "Hero", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWW" };
    /* As the host sends them (sis_text): '#' is the font's full-width 81 94, at most 9 bytes, so
     * "WWWW#999" is the widest code that fits. */
    static const char* const codes[2] = { "HERO\x81\x94" "162", "WWWW\x81\x94" "999" };
    MuRankedSetupResult previous;
    unsigned i, swap = ranked_setup_test() == 2;
    memset(&previous, 0, sizeof previous);
    previous.stage = 31; previous.fighters[0].character = 2; previous.fighters[1].character = 20;
    last_match.connection_state = MU_SLP_MM_CONNECTION_SUCCESS;
    last_match.local_index = 0; last_match.remote_index = 1;
    for (i = 0; i < 2; ++i) {
        memset(last_match.names[i], 0, sizeof last_match.names[i]);
        memset(last_match.codes[i], 0, sizeof last_match.codes[i]);
        if (ranked_setup_test() == 3) continue;
        strncpy(last_match.names[i], names[i ^ swap], sizeof last_match.names[i] - 1);
        strncpy(last_match.codes[i], codes[i ^ swap], sizeof last_match.codes[i] - 1);
    }
    mu_ranked_set_reset();
    mu_ranked_setup_model_init(model, &v1, set, 0, &previous);
    return 1;
}
extern int (*mu_ranked_setup_test_begin)(MuRankedSetupModel*, MuRankedSet*);
extern int mu_ranked_test_ranks;
static GameModeState ranked_setup_test_states[] = {
    { MU_SLP_STATE_GAME_SETUP, lbDvdPreload_3, 0, setup_prep, setup_decide,
      { GS_SLIPPI_GAME_SETUP, NULL, NULL } },
    { GM_GAMEMODESTATE_TERMINATE },
};

/* main.asm, once at boot: the online major, and the online bytes cleared. The '#' key of the name
 * entry belongs to the name-entry owner (see s6-core-api.md). */
void mu_slippi_scene_install(void)
{
    GameMode* mode;
    if (!mu_slippi_menus_enabled()) {
        return;
    }
    slp.code_entry = 0;
    slp.pause = 0;
    for (mode = gm_GetAllGameModes(); mode->kind != GM_COUNT; mode++) {
        if (mode->kind == GM_HANYU_CSS) {
            mode->preloaded = true;
            mode->on_load = online_on_load;
            mode->on_unload = online_on_unload;
            mode->states = online_states;
            if (ranked_setup_test()) {
                mode->states = ranked_setup_test_states;
                mu_ranked_setup_test_begin = ranked_setup_test_begin;
                mu_ranked_test_ranks = 1;
            }
            installed = 1;
            break;
        }
    }
}
