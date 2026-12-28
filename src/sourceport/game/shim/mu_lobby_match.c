/* The YouGame lobby room's online match (slippi-crt-recomp): the room's rules and game mode on the match Slippi's
 * setup starts (shim/mu_online.c calls it), and the game mode the game's own checks ask for. Apart from mu_lobby.c,
 * which speaks to the host: the game's headers and the host's don't mix. Design: docs/lobby-design-2026-12-18.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include <string.h>
#include <dolphin/os.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmstamina.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/gm/types.h>
#include <melee/lb/lbcardgame.h>
#include <melee/mn/mnname.h>
#include <melee/mn/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/tobj.h>

static int lobby_special;   /* the running lobby match's game mode (mu_lobby_match_setup) */
static int lobby_match_on;  /* a lobby match was set up (cleared on the select) */
static char lobby_tags[6][20];   /* the name tag each match slot's player chose (the game's text) */
/* A connected lobby match's netplay index -> game port (the room's ports; the user, 2026-12-20: ports 1 and 4 played as
 * 1 and 2). Set at the online match's start, kept through its Sudden Death and runback rounds, off on the select. */
static signed char lobby_net_port[4];
static int lobby_net_on;
/* The room's last match went to Sudden Death: what everybody had before it. */
static struct { unsigned char on, tied, alive, stocks; unsigned short percent; } lobby_tie[6];
static int lobby_net_last;   /* the last online lobby match kept the room's ports (read on the select, after it) */

/* The player colour (docs/lobby-design-2026-12-18.md, "Player colour"): looks only, never the match's state. */
static void color_tree(HSD_JObj* j, unsigned char r, unsigned char g, unsigned char b, int depth)
{
    for (; j != NULL && depth < 8; j = j->next) {
        HSD_DObj* d;
        if (!(j->flags & (JOBJ_PTCL | JOBJ_SPLINE))) {
            for (d = j->u.dobj; d != NULL; d = d->next) {
                if (d->mobj != NULL && d->mobj->mat != NULL) {
                    d->mobj->mat->diffuse.r = r;
                    d->mobj->mat->diffuse.g = g;
                    d->mobj->mat->diffuse.b = b;
                }
            }
        }
        color_tree(j->child, r, g, b, depth + 1);
    }
}

int mu_player_color_jobj(void* jobj, int port)
{
    unsigned char r, g, b;
    HSD_JObj* j = (HSD_JObj*) jobj;
    if (j == NULL || !mu_player_color(port, &r, &g, &b)) return 0;
    {
        HSD_DObj* d;
        if (!(j->flags & (JOBJ_PTCL | JOBJ_SPLINE))) {
            for (d = j->u.dobj; d != NULL; d = d->next) {
                if (d->mobj != NULL && d->mobj->mat != NULL) {
                    d->mobj->mat->diffuse.r = r;
                    d->mobj->mat->diffuse.g = g;
                    d->mobj->mat->diffuse.b = b;
                }
            }
        }
    }
    color_tree(j->child, r, g, b, 0);
    return 1;
}

int mu_player_color_dobj(void* jobj, int port, int index, int scale)
{
    unsigned char r, g, b;
    HSD_JObj* j = (HSD_JObj*) jobj;
    HSD_DObj* d;
    if (j == NULL || (j->flags & (JOBJ_PTCL | JOBJ_SPLINE)) || !mu_player_color(port, &r, &g, &b)) return 0;
    for (d = j->u.dobj; d != NULL && index > 0; d = d->next) index--;
    if (d == NULL || d->mobj == NULL || d->mobj->mat == NULL) return 0;
    d->mobj->mat->diffuse.r = (unsigned char) (r * scale / 255);
    d->mobj->mat->diffuse.g = (unsigned char) (g * scale / 255);
    d->mobj->mat->diffuse.b = (unsigned char) (b * scale / 255);
    return 1;
}

/* The select door's port colour (its background joint): vanilla's is the picture blended between two TEV colours a
 * port, light (konst) and dark (tev0): P1 0.9,0.3,0.3 / 0.6,0,0; P2 0.3,0.3,0.9 / 0,0,0.6; P3 1,0.8,0 / 0.7,0.5,0;
 * P4 0,0.7,0 / 0,0.3,0; CPU 0.4 / 0.1 grey (MnSlChr, the menu model's joint 0x29 texture animation). The dark is the
 * light less 0.3 in each channel (P4 alone takes 0.4 off its green): the player colour is the light, the dark the same
 * rule. Materials are left as vanilla's (the emblem over it is 40% black, so it stays a darker shade). */
static void door_tree(HSD_JObj* j, const unsigned char c[3], int depth)
{
    for (; j != NULL && depth < 8; j = j->next) {
        HSD_DObj* d;
        if (!(j->flags & (JOBJ_PTCL | JOBJ_SPLINE))) {
            for (d = j->u.dobj; d != NULL; d = d->next) {
                HSD_TObj* t;
                for (t = d->mobj != NULL ? d->mobj->tobj : NULL; t != NULL; t = t->next) {
                    if (t->tev != NULL) {
                        int i;
                        u8* k = &t->tev->konst.r;
                        u8* t0 = &t->tev->tev0.r;
                        for (i = 0; i < 3; i++) {
                            k[i] = c[i];
                            t0[i] = (u8) (c[i] > 77 ? c[i] - 77 : 0);
                        }
                    }
                }
            }
        }
        door_tree(j->child, c, depth + 1);
    }
}

/* A name tag made in the lobby's profile maker into the save's first free slot, as Name Entry does it. 0 when the save
 * has it already. */
int mu_lobby_tag_save(int slot, const char* tag)
{
    char* name;
    if (IsNameUnique((char*) tag)) {   /* (true: a slot has it) */
        return 0;
    }
    CreateNameAtIndex(slot);
    name = (char*) GetPersistentNameData(slot) + offsetof(struct NameTagData, namedata);
    memcpy(name, tag, strlen(tag) + 1);   /* four letters fill namedata; their end is the byte after it */
    lbCardGame_SaveChanges();
    return 1;
}

int mu_player_color_door(void* jobj, int port)
{
    unsigned char c[3];
    HSD_JObj* j = (HSD_JObj*) jobj;
    if (j == NULL || !mu_player_color(port, &c[0], &c[1], &c[2])) return 0;
    {
        HSD_JObj* only = j->next;   /* this joint and its children, not its siblings */
        j->next = NULL;
        door_tree(j, c, 0);
        j->next = only;
    }
    return 1;
}

int mu_lobby_match_teams(void)
{
    return gm_8016B168() ? 1 : 0;
}

int mu_player_color_shield(int port)
{
    unsigned char c[3];
    int m, i;
    if (!mu_player_color(port, &c[0], &c[1], &c[2])) return -1;
    m = c[0] > c[1] ? c[0] : c[1];
    if (c[2] > m) m = c[2];
    if (m < 160) {
        /* Lightened toward white until its brightest part reaches 160 (black becomes grey). */
        for (i = 0; i < 3; i++) c[i] = (unsigned char) (255 - (255 - c[i]) * (255 - 160) / (255 - m));
    }
    return (c[0] << 16) | (c[1] << 8) | c[2];
}

int mu_lobby_net_load(void)
{
    MuLobbyInfo info;
    int k, seen = 0;
    if (lobby_net_on && mu_contest_online()) {   /* its scenes keep the first one's, whoever has left the room since */
        return 1;
    }
    lobby_net_on = 0;
    lobby_net_last = 0;
    if (!mu_lobby_info(&info) || info.phase != 2 || info.net != 2 || !info.net_map) return 0;
    for (k = 0; k < 4; k++) {
        const int p = info.net_port[k];
        if (p < 0 || p > 3 || (seen & (1 << p))) return 0;   /* not a full map of the four ports: none */
        seen |= 1 << p;
        lobby_net_port[k] = (signed char) p;
    }
    lobby_net_on = 1;
    lobby_net_last = 1;
    OSReport("lobby: the match's ports by netplay index: %d %d %d %d\n", lobby_net_port[0] + 1, lobby_net_port[1] + 1,
             lobby_net_port[2] + 1, lobby_net_port[3] + 1);
    return 1;
}

int mu_lobby_net_kept(void)
{
    return lobby_net_last;
}

int mu_lobby_net_port(int net_index)
{
    if (!lobby_net_on || net_index < 0 || net_index > 3) return net_index;
    return lobby_net_port[net_index];
}

/* War Mode (shim/mu_war.c): a Stock match with the room's stocks, whatever the room's mode is. */
static void war_setup(StartMeleeData* data, const MuLobbyInfo* info)
{
    StartMeleeRules* r = &data->rules;
    int i;
    r->match_kind = 1;
    r->is_stock = 1;
    r->x3_0 = 0;   /* no score display */
    r->timer_enabled = info->rule_time != 0;
    r->time_limit = (u32) info->rule_time * 60;
    for (i = 0; i < 6; i++) {
        data->players[i].stocks = (s8) info->rule_stocks;
    }
    mu_war_rules(r, 1);
}

/* Tennis Mode (shim/mu_tennis.c) is a Time match with the room's time limit, if it has one: a won game ends it too. */
static void tennis_setup(StartMeleeData* data, const MuLobbyInfo* info)
{
    StartMeleeRules* r = &data->rules;
    r->match_kind = 0;
    r->is_stock = 0;
    r->timer_enabled = info->rule_time != 0;
    r->time_limit = (u32) info->rule_time * 60;
    r->x2_5 = 0;   /* no "SCORE +1 / -1" over a KO: it is not the score here (Sudden Death turns it off the same way) */
    mu_tennis_rules(r);
}

/* Smashketball and Soccer (shim/mu_hoops.c): on their courts, in Dream Land N64's place, to the room's goals
 * (rule_stocks), with the room's time limit if it has one. */
static void hoops_setup(StartMeleeData* data, const MuLobbyInfo* info)
{
    StartMeleeRules* r = &data->rules;
    r->timer_enabled = info->rule_time != 0;
    r->time_limit = (u32) info->rule_time * 60;
    mu_hoops_rules(r, info->rule_special - 16, info->rule_stocks);
    r->stkind = St_Kind_OldPupupu;
}

/* King of the Hill (shim/mu_hill.c): any stage, to the room's seconds (rule_stocks), with its time limit if it has one. */
static void hill_setup(StartMeleeData* data, const MuLobbyInfo* info)
{
    StartMeleeRules* r = &data->rules;
    r->timer_enabled = info->rule_time != 0;
    r->time_limit = (u32) info->rule_time * 60;
    mu_hill_rules(r, info->rule_stocks);
}

/* Stadium (15) runs its own matches (shim/mu_contest_net.c). Ironman (16) is played by the room's own rules: its run is the
 * select's (docs/ironman-mode-2026-12-24.md). */
static int special_unknown(int special)
{
    return special > 21 || special == 15;
}

/* Stamina, Super Sudden Death and Fixed-Camera leave something of theirs outside the recorded match (a function called at its
 * start, the game mode asked for by its number): they are named in it, as our own modes are, for whoever plays it back. */
#define SPECIAL_MAGIC 0x53504C00u   /* "SPL", the game mode */
static int replay_special;

/* The room's game mode on a match, as each Special Melee mode's scene sets it up (gm/gmstamina.c gm_801B931C,
 * gmsupersudden.c fn_801B8C5C, gmgiant.c fn_801B9060, gmtiny.c fn_801B8E50, gminvisible.c initVsPlayer,
 * gmsinglebutton.c fn_801BA1B4, gmlightning.c fn_801BA7AC, gmslomo.c fn_801BA5B4, gmfixedcamera.c fn_801B9FB8). */
static void special_setup(StartMeleeData* data, const MuLobbyInfo* info)
{
    StartMeleeRules* r = &data->rules;
    int i;
    for (i = 0; i < 6; i++) {
        PlayerInitData* p = &data->players[i];
        switch (info->rule_special) {
        case 1:   /* Stamina */
            p->xC_b7 = 1;
            p->stocks = 1;
            p->hp = 150;
            break;
        case 2: p->damage1 = 300; break;   /* Super Sudden Death */
        case 3: p->model_scale = 1.8f; p->defense_ratio = 1.0f; p->attack_ratio = 1.5f; p->xB = 2; break;   /* Giant */
        case 4: p->model_scale = 0.35f; p->defense_ratio = 0.5f; p->attack_ratio = 1.0f; p->xB = 1; break;  /* Tiny */
        case 5: p->vs_invisible = 1; break;
        default: break;
        }
    }
    if (info->rule_special == 1 || info->rule_special == 2 || info->rule_special == 9) {
        r->x1C_pad[0] = SPECIAL_MAGIC | (u32) info->rule_special;
    }
    switch (info->rule_special) {
    case 1:
        r->x2_5 = 0;
        r->timer_enabled = 0;
        r->match_kind = 1;
        r->on_match_start = fn_801B9850;
        r->x3_0 = 0;
        /* Stamina's count of players left reads its own mode's Team Battle. */
        gmMainLib_804D3EE0->modes.table[GmVsMode_Stamina].start.rules.is_teams = r->is_teams;
        break;
    case 6: r->single_button = 1; break;
    case 7: r->game_speed = 1.25f; break;   /* Lightning */
    case 8: r->game_speed = 0.5f; break;    /* Slo-Mo */
    case 9: r->on_unpause_override = gm_80165290; break;   /* Fixed-Camera */
    case 10: war_setup(data, info); break;
    case 11: tennis_setup(data, info); break;
    case 12: mu_tag_rules(r); break;     /* Tag and Turbo: the room's own rules (shim/mu_tag.c, mu_turbo.c) */
    case 13: mu_turbo_rules(r); break;
    case 14:                             /* Volleyball: on its court, in Dream Land N64's place (shim/mu_volley.c) */
        mu_volley_rules(r);
        r->stkind = St_Kind_OldPupupu;
        break;
    case 17: case 18: hoops_setup(data, info); break;
    case 19: hill_setup(data, info); break;
    case 20: mu_knockback_rules(r); break;   /* the room's own rules (shim/mu_knockback.c) */
    case 21:                             /* Hazard: Tennis's match, with pieces put down between its points (shim/mu_hazard.c) */
        tennis_setup(data, info);
        mu_hazard_rules(r);
        break;
    default: break;
    }
}

/* Ironman: a port that was alive at its last match's end starts with what it had left (Rules::iron_keep_*). `damage` is the
 * percent the match starts with; after a KO it is damage1, 0. */
static void iron_start(PlayerInitData* p, const MuLobbyPortInfo* port, const MuLobbyInfo* info)
{
    if (info->rule_special != 16) {
        return;
    }
    if (info->rule_mode == 1 && port->iron_stocks != 0) {
        p->stocks = (s8) port->iron_stocks;
    }
    p->damage = port->iron_percent;
}

void mu_lobby_match_tie(StartMeleeData* data, const MatchEnd* end)
{
    int i;
    for (i = 0; i < 6; i++) {
        const struct MatchPlayerData* p = &end->player_standings[i];
        const int place = end->is_teams == 1 ? end->team_standings[p->team].is_big_loser : p->is_big_loser;
        data->players[i].damage = 0;   /* Sudden Death has its own */
        lobby_tie[i].on = p->pkind != Gm_PKind_NA;
        lobby_tie[i].alive = end->match_kind != 1 || p->stocks > 0;
        lobby_tie[i].tied = place == 0 && (lobby_tie[i].alive || p->x28 >= end->frame_count);
        lobby_tie[i].stocks = (unsigned char) p->stocks;
        lobby_tie[i].percent = p->percent;
    }
}

void mu_lobby_match_kept(const MatchEnd* end, int winners, int quit)
{
    MuLobbyInfo info;
    int i;
    if (!mu_lobby_info(&info) || info.rule_special != 16) {
        return;
    }
    for (i = 0; i < 6; i++) {
        const struct MatchPlayerData* p = &end->player_standings[i];
        int stocks = p->stocks, percent = p->percent;
        if (lobby_tie[i].on) {   /* Sudden Death only says who of the tied is still alive */
            if (lobby_tie[i].tied ? quit < 0 && !(winners >> i & 1) : !lobby_tie[i].alive) {
                continue;
            }
            stocks = lobby_tie[i].alive ? lobby_tie[i].stocks : 1;
            percent = lobby_tie[i].alive ? lobby_tie[i].percent : 0;
        } else if (p->pkind == Gm_PKind_NA || (end->match_kind == 1 && stocks <= 0)) {
            continue;
        }
        if (i != quit) {
            mu_lobby_kept(i, stocks > 0 ? stocks : 1, percent);
        }
    }
}

/* A room's match with every player on this PC: the room's game mode on vanilla's own setup (the rest of the rules are
 * the select's, which follow the room). Its Sudden Death (before gm_SetupSuddenDeath) keeps the mode, as vanilla's
 * Special Melee does, except War, Tennis, Tag and Hazard Mode: one KO decides it. A connected match (net 2) is mu_lobby_match_setup's. */
void mu_lobby_match_local(StartMeleeData* data, int sudden_death)
{
    MuLobbyInfo info;
    if (gm_GetCurrentGameMode() != GM_VS || !mu_lobby_info(&info) || info.phase != 2 || info.net != 0 ||
        special_unknown(info.rule_special) || info.rule_stocks < 1 || info.rule_stocks > 99)
    {
        return;
    }
    if (sudden_death && ((info.rule_special >= 10 && info.rule_special <= 12) || info.rule_special == 21)) {
        mu_war_rules(&data->rules, 0);
    } else {
        special_setup(data, &info);
    }
    if (sudden_death) {
        mu_lobby_match_tie(data, &gmVsMelee_VsExitInfo.match_end);
    } else {
        int i;
        memset(lobby_tie, 0, sizeof lobby_tie);
        for (i = 0; i < 6; i++) {
            iron_start(&data->players[i], &info.port[i], &info);
        }
    }
    lobby_special = info.rule_special;
    OSReport("lobby: a match on this PC, game mode %d%s\n", info.rule_special, sudden_death ? ", Sudden Death" : "");
}

/* A lobby room's online match, after Slippi's setup has been read into `data` (its players, teams, stage and seed):
 * the room's rules and game mode on top. Every game reads the same room (its rules change only on the select), so
 * every game starts the same match. The rules as vanilla's VS mode makes them from the rules screen (gm_1601.c
 * gm_80167BC8); handicaps from the room's ports (Auto as On: the name tags' saved handicaps are each PC's own); then
 * the game mode's own setup (special_setup). */
void mu_lobby_match_setup(StartMeleeData* data)
{
    MuLobbyInfo info;
    StartMeleeRules* r = &data->rules;
    int i, k;
    lobby_special = 0;
    lobby_match_on = 0;
    memset(lobby_tags, 0, sizeof lobby_tags);
    memset(lobby_tie, 0, sizeof lobby_tie);
    if (!mu_lobby_info(&info) || info.phase != 2 || info.net != 2) return;
    if (info.rule_mode > 3 || info.rule_stocks < 1 || info.rule_damage < 5 || info.rule_damage > 20 ||
        info.rule_handicap > 2 || special_unknown(info.rule_special))
    {
        return;
    }
    r->match_kind = info.rule_mode;
    r->is_stock = info.rule_mode == 1;
    r->timer_enabled = info.rule_time != 0;
    r->time_limit = (u32) info.rule_time * 60;
    r->x30 = 0.1f * info.rule_damage;
    for (i = 0; i < 6; i++) {
        data->players[i].stocks = (s8) info.rule_stocks;
        data->players[i].attack_ratio = 1.0f;
        data->players[i].defense_ratio = 1.0f;
    }
    /* Slippi's setup put the players at their netplay indices: each to their room port (the map is the same on every
     * game, so they all start the same match). */
    if (lobby_net_on) {
        PlayerInitData by_net[4];
        memcpy(by_net, data->players, sizeof by_net);
        for (i = 0; i < 4; i++) {
            data->players[lobby_net_port[i]] = by_net[i];
        }
    }
    /* The match's players: at their room ports (the map above), else the setup's fighting ports in order. */
    k = 0;
    for (i = 0; i < 6 && k < 6; i++) {
        const int kind = info.port[i].kind;
        if (kind != 1 && kind != 2 && kind != 3) continue;
        if (lobby_net_on) k = i;
        if (kind == 1) {   /* the name tag a human chose, over their fighter (their lobby tag is under their port) */
            int c, n = 0;
            for (c = 0; c < 19 && info.port[i].tag[c] != 0; c++) {
                if (info.port[i].tag[c] != '%') lobby_tags[k][n++] = info.port[i].tag[c];   /* the text is a format */
            }
            lobby_tags[k][n] = 0;
        }
        iron_start(&data->players[k], &info.port[i], &info);
        if (info.rule_handicap != 0) {
            int h = info.port[i].handicap;
            if (h < 1) h = 1;
            if (h > 9) h = 9;
            data->players[k].handicap = (s8) h;
            data->players[k].attack_ratio = fn_8016419C((u8) h);
            data->players[k].defense_ratio = fn_801641B4((u8) h);
        }
        k++;
    }
    special_setup(data, &info);
    lobby_special = info.rule_special;
    lobby_match_on = 1;
    OSReport("lobby: the match's rules: mode %d, time %d, stocks %d, damage %d, handicap %d, game mode %d\n", info.rule_mode,
             info.rule_time, info.rule_stocks, info.rule_damage, info.rule_handicap, info.rule_special);
}

/* A recorded match's rules, about to be played back. */
void mu_lobby_replay_rules(StartMeleeRules* r)
{
    const u32 word = r->x1C_pad[0];
    replay_special = (word & 0xFFFFFF00u) == SPECIAL_MAGIC ? (int) (word & 0xFF) : 0;
    if (replay_special == 1) {
        r->on_match_start = fn_801B9850;
        gmMainLib_804D3EE0->modes.table[GmVsMode_Stamina].start.rules.is_teams = r->is_teams;
    } else if (replay_special == 9) {
        r->on_unpause_override = gm_80165290;
    }
}

int mu_lobby_special_now(void)
{
    if (mu_replay_on()) {
        return replay_special;
    }
    return gm_GetCurrentGameMode() == GM_VS ? lobby_special : 0;
}

void mu_lobby_special_clear(void)
{
    lobby_special = 0;
    lobby_match_on = 0;
    lobby_net_on = 0;
}

/* Skip results applies to the room's match however it is played: online (mu_lobby_match_now) or with every player on
 * this PC (net 0, which keeps vanilla's rules and so never sets lobby_match_on; the user's report, 2026-12-20). */
int mu_lobby_skip_results_now(void)
{
    MuLobbyInfo info;
    return gm_GetCurrentGameMode() == GM_VS && mu_lobby_info(&info) && info.phase == 2 && info.skip_results;
}

int mu_lobby_match_forms_set(void)
{
    MuLobbyInfo info;
    return gm_GetCurrentGameMode() == GM_VS && mu_lobby_info(&info) && info.phase == 2;
}

int mu_lobby_match_now(void)
{
    return lobby_match_on && gm_GetCurrentGameMode() == GM_VS;
}

char* mu_lobby_match_tag(int slot)
{
    if (!lobby_match_on || slot < 0 || slot >= 6 || lobby_tags[slot][0] == 0 || gm_GetCurrentGameMode() != GM_VS) {
        return NULL;
    }
    return lobby_tags[slot];
}
