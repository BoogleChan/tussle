#ifndef MU_EGG_RULES_H
#define MU_EGG_RULES_H
/* Who scores when an egg breaks: Eggs-ercise's rules for several players (training_ce/src/eggs.c), kept apart from the
 * event so a game mode of its own can use them. Plain C with nothing of the game's in it: the caller owns the eggs and
 * says who hit which one and how hard. The state is the caller's too (savestates and rollback copy it with the rest).
 *
 *   MuEggRules rules;
 *   mu_egg_rules_start(&rules, MU_EGG_RACE);
 *   on a hit: if (mu_egg_rules_hit(&rules, egg, slot, damage, 12) != MU_EGG_WHOLE) the egg breaks: make the next one
 */

enum {
    MU_EGG_RACE,    /* one egg: whoever breaks it scores */
    MU_EGG_COOP,    /* one egg: everyone breaks it for one count */
    MU_EGG_EACH,    /* an egg each: only its own player's hits count */
    MU_EGG_MODES
};
enum { MU_EGG_PLAYERS = 6 };
enum { MU_EGG_WHOLE = -2, MU_EGG_NOBODY = -1 };   /* mu_egg_rules_hit's answers besides the player who scored */

typedef struct MuEggRules {
    int mode;
    int score[MU_EGG_PLAYERS];    /* by player; MU_EGG_COOP: everyone's in [0] */
    int damage[MU_EGG_PLAYERS];   /* on each egg so far */
} MuEggRules;

static inline void mu_egg_rules_start(MuEggRules* r, int mode)
{
    int i;
    r->mode = mode >= 0 && mode < MU_EGG_MODES ? mode : MU_EGG_RACE;
    for (i = 0; i < MU_EGG_PLAYERS; i++) {
        r->score[i] = 0;
        r->damage[i] = 0;
    }
}

/* A new egg in place of `egg`. */
static inline void mu_egg_rules_spawn(MuEggRules* r, int egg)
{
    if (egg >= 0 && egg < MU_EGG_PLAYERS) {
        r->damage[egg] = 0;
    }
}

/* `player` (a match slot, or anything else: nobody, a stage's or an item's own hit) hit `egg` (MU_EGG_EACH: its owner's
 * slot; otherwise 0). The player whose hit broke it, MU_EGG_NOBODY when it broke with no one to score, or MU_EGG_WHOLE. */
static inline int mu_egg_rules_hit(MuEggRules* r, int egg, int player, int damage, int threshold)
{
    if (egg < 0 || egg >= MU_EGG_PLAYERS || (r->mode == MU_EGG_EACH && player != egg)) {
        return MU_EGG_WHOLE;
    }
    r->damage[egg] += damage;
    if (r->damage[egg] < threshold) {
        return MU_EGG_WHOLE;
    }
    if (r->mode == MU_EGG_COOP) {
        r->score[0]++;
        return player >= 0 && player < MU_EGG_PLAYERS ? player : MU_EGG_NOBODY;
    }
    if (player < 0 || player >= MU_EGG_PLAYERS) {
        return MU_EGG_NOBODY;
    }
    r->score[player]++;
    return player;
}

/* The one player with the most, or -1 on a tie (or with no one having any). */
static inline int mu_egg_rules_leader(const MuEggRules* r)
{
    int best = 0, who = -1, i;
    for (i = 0; i < MU_EGG_PLAYERS; i++) {
        if (r->score[i] > best) {
            best = r->score[i];
            who = i;
        } else if (r->score[i] == best) {
            who = -1;
        }
    }
    return who;
}

#endif
