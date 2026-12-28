/* War Mode (a lobby room's game mode, the user, 2026-12-21): whoever loses a stock, an opponent gains it.
 *
 * - The stock goes to the last opponent who hit the player during this life, however long ago: a self-destruct pays
 *   too. Vanilla's own last hitter (dmg.x18c4_source_ply) is forgotten after a while on the ground, so this file keeps
 *   its own, fed by the one function every hit passes (ft/ftcoll.c ftColl_8007861C).
 * - A team-mate's hits and the player's own never count. If the last opponent is out of the match, the one before who
 *   is still in it; if nobody hit the player, a random opponent still in it (the game's own random numbers, so every
 *   game of the match and its replay pick the same one).
 * - The frame's deaths are settled together, before the match looks whether it is over: two players trading their last
 *   stocks each get the other's. A player who was already out never comes back through a late hit.
 *
 * The mode travels in the match's rules (StartMeleeRules::x1C_pad, a word the game never reads, which Slippi's game
 * info block carries), so a replay of the match, and anyone watching it, plays it as War Mode too. All state is this
 * file's statics: part of the rollback snapshots. Test: tests/war.c. Design: docs/lobby-design-2026-12-18.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/mn/types.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/random.h>

#define WAR_MAGIC 0x57415231u   /* "WAR1" */
#define WAR_PLAYERS 6
#define WAR_MAX 99              /* the stock display's most */

static int war_on;
static u32 war_hits;                              /* hits so far: a later hit has the higher number */
static u32 war_hit[WAR_PLAYERS][WAR_PLAYERS];     /* [victim][opponent]: their last hit this life; 0 none */
static u8 war_died[WAR_PLAYERS];                  /* lost a stock, not settled yet */

void mu_war_rules(StartMeleeRules* rules, int on)
{
    rules->x1C_pad[0] = on ? WAR_MAGIC : 0;
}

void mu_war_match_start(const StartMeleeRules* rules)
{
    war_on = rules->x1C_pad[0] == WAR_MAGIC && rules->is_stock && rules->match_kind == 1 &&
             (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    war_hits = 0;
    memset(war_hit, 0, sizeof war_hit);
    memset(war_died, 0, sizeof war_died);
}

int mu_war_now(void)
{
    return war_on;
}

static int war_plays(int slot)
{
    const int kind = Player_GetPlayerSlotType(slot);
    return kind == Gm_PKind_Human || kind == Gm_PKind_Cpu;
}

static int war_opponents(int a, int b)
{
    return a != b && !(gm_8016B168() && Player_GetTeam(a) == Player_GetTeam(b));
}

void mu_war_hit(int attacker, int victim)
{
    if (!war_on || attacker < 0 || attacker >= WAR_PLAYERS || victim < 0 || victim >= WAR_PLAYERS ||
        !war_opponents(attacker, victim))
    {
        return;
    }
    war_hit[victim][attacker] = ++war_hits;
}

/* Before the stock is taken off. */
void mu_war_stock_lost(int slot)
{
    if (war_on && slot >= 0 && slot < WAR_PLAYERS && Player_GetStocks(slot) > 0) {
        war_died[slot] = 1;
    }
}

int mu_war_waiting(int slot)
{
    return war_died[slot];
}

/* Who gets `victim`'s stock; `in`: the players in the match, those who died this frame included. -1: nobody. */
static int war_receiver(int victim, const u8* in)
{
    int list[WAR_PLAYERS];
    int i, n = 0, best = -1;
    for (i = 0; i < WAR_PLAYERS; i++) {
        if (!in[i] || !war_opponents(i, victim)) {
            continue;
        }
        list[n++] = i;
        if (war_hit[victim][i] != 0 && (best < 0 || war_hit[victim][i] > war_hit[victim][best])) {
            best = i;
        }
    }
    if (best >= 0 || n == 0) {
        return best;
    }
    return list[n > 1 ? HSD_Randi(n) : 0];
}

/* Once a frame, before the match's outcome is worked out. */
void mu_war_settle(void)
{
    u8 in[WAR_PLAYERS], gain[WAR_PLAYERS];
    int i, any = 0;
    if (!war_on) {
        return;
    }
    for (i = 0; i < WAR_PLAYERS; i++) {
        any |= war_died[i];
    }
    if (!any) {
        return;
    }
    memset(gain, 0, sizeof gain);
    for (i = 0; i < WAR_PLAYERS; i++) {
        in[i] = (u8) (war_plays(i) && (Player_GetStocks(i) > 0 || war_died[i]));
    }
    for (i = 0; i < WAR_PLAYERS; i++) {
        if (war_died[i]) {
            const int to = war_receiver(i, in);
            if (to >= 0) {
                mu_stock_fly(i, to, Player_GetStocks(to) + gain[to]);
                gain[to]++;
            }
        }
    }
    for (i = 0; i < WAR_PLAYERS; i++) {
        if (gain[i] != 0) {
            const int had = Player_GetStocks(i);
            Player_SetStocks(i, had + gain[i] > WAR_MAX ? WAR_MAX : had + gain[i]);
            if (had <= 0) {
                mu_player_back_in(i);   /* out this very frame, and in again */
            }
        }
        if (war_died[i]) {
            war_died[i] = 0;
            memset(war_hit[i], 0, sizeof war_hit[i]);   /* a new life */
        }
    }
}
