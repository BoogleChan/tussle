/* War Mode's stock transfer (shim/mu_war.c) with the game's side stubbed: who gets a lost stock.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "../shim/mu_war.c"

static int stocks[6], kind[6], team[6], teams, mode, replay, randi_calls, randi_value, back_in[6];
s32 Player_GetStocks(int s) { return stocks[s]; }
void Player_SetStocks(int s, int n) { stocks[s] = n; }
Gm_PKind Player_GetPlayerSlotType(s32 s) { return kind[s]; }
int Player_GetTeam(int s) { return team[s]; }
bool gm_8016B168(void) { return teams; }
u8 gm_GetCurrentGameMode(void) { return (u8) mode; }
int mu_replay_on(void) { return replay; }
s32 HSD_Randi(s32 n) { randi_calls++; return randi_value % n; }
void mu_player_back_in(int s) { back_in[s]++; }
void mu_stock_fly(int from, int to, int had) { (void) from; (void) to; (void) had; }

static int failed;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

static void start(int players, int n, int in_teams)
{
    StartMeleeRules r;
    int i;
    memset(&r, 0, sizeof r);
    r.match_kind = 1;
    r.is_stock = 1;
    mu_war_rules(&r, 1);
    mode = GM_VS;
    replay = 0;
    teams = in_teams;
    randi_calls = randi_value = 0;
    for (i = 0; i < 6; i++) {
        kind[i] = i < players ? Gm_PKind_Human : Gm_PKind_NA;
        stocks[i] = i < players ? n : 0;
        team[i] = i / 2;   /* 0 and 1 against 2 and 3 */
        back_in[i] = 0;
    }
    mu_war_match_start(&r);
}
static void die(int s) { mu_war_stock_lost(s); if (stocks[s] > 0) stocks[s]--; }
static int is(int a, int b, int c, int d) { return stocks[0] == a && stocks[1] == b && stocks[2] == c && stocks[3] == d; }

int main(void)
{
    StartMeleeRules off;
    start(2, 4, 0);   /* a KO; then a self-destruct nobody caused */
    mu_war_hit(0, 1); die(1); mu_war_settle();
    CHECK(is(5, 3, 0, 0) && randi_calls == 0);
    die(0); mu_war_settle(); mu_war_settle();
    CHECK(is(4, 4, 0, 0));
    start(4, 4, 0);   /* the last hitter, not the first; own hits don't count; a new life forgets */
    mu_war_hit(1, 0); mu_war_hit(2, 0); mu_war_hit(0, 0); die(0); mu_war_settle();
    CHECK(is(3, 4, 5, 4));
    randi_value = 2; die(0); mu_war_settle();   /* nobody this life: random of 1, 2, 3 */
    CHECK(is(2, 4, 5, 5) && randi_calls == 1);
    start(4, 4, 1);   /* a team-mate's hit never counts */
    mu_war_hit(3, 0); mu_war_hit(1, 0); die(0); mu_war_settle();
    CHECK(is(3, 4, 4, 5));
    randi_value = 1; mu_war_hit(1, 0); die(0); mu_war_settle();   /* only the team-mate: a random opponent */
    CHECK(is(2, 4, 4, 6));
    start(4, 2, 0);   /* the last hitter is out: the one before; out stays out */
    stocks[2] = 0; mu_war_hit(3, 0); mu_war_hit(2, 0); die(0); mu_war_settle();
    CHECK(is(1, 2, 0, 3));
    start(2, 1, 0);   /* both last stocks in one frame: both play on */
    mu_war_hit(0, 1); mu_war_hit(1, 0); die(0); die(1); mu_war_settle();
    CHECK(is(1, 1, 0, 0) && back_in[0] == 1 && back_in[1] == 1);
    die(1); mu_war_settle();
    CHECK(is(2, 0, 0, 0));
    start(2, 99, 0); die(0); mu_war_settle();   /* the display's most */
    CHECK(is(98, 99, 0, 0));
    start(2, 4, 0);   /* a match without the mode, and one that isn't VS */
    memset(&off, 0, sizeof off);
    off.match_kind = 1; off.is_stock = 1;
    mu_war_match_start(&off); die(0); mu_war_settle();
    CHECK(!mu_war_now() && is(3, 4, 0, 0));
    mu_war_rules(&off, 1); mode = GM_TRAINING; mu_war_match_start(&off);
    CHECK(!mu_war_now());
    replay = 1; mu_war_match_start(&off);
    CHECK(mu_war_now());
    if (!failed) printf("war: all checks passed\n");
    return failed;
}
