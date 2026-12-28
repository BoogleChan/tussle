/* Random Knockback (a lobby room's game mode, the user, 2026-12-26; Smash Remix's "Knockback: Random"): every move sends
 * people at an angle drawn when the match starts, and keeps it for the match. Damage and power are the move's own.
 *
 * - The angle belongs to the player, the fighter and the motion: a player's moves differ from another's on the same
 *   fighter, Nana's are Popo's, Zelda's and Sheik's are their own, and a special in the air may differ from the same one
 *   on the ground. Throws have one too. Projectiles and items keep theirs.
 * - Remix's chances: 60 in 100 for 45 to 135 degrees (up), 15 for 180 to 360 (down), 15 for any, 10 for the Sakurai
 *   angle (361, the game's own rule by strength and ground or air).
 *
 * An angle is worked out from the match's seed when a hitbox asks, so there is no table and nothing to roll back; the
 * seed is the same in every game of the match and in its replay (mu_online_start_melee, mu_replay_start_melee). The mode
 * travels in the match's rules as War Mode does (mu_war.c). Design: docs/random-knockback-2026-12-26.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <melee/ft/fighter.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/types.h>
#include <melee/mn/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/random.h>

#define KNOCKBACK_MAGIC 0x524B4231u   /* "RKB1" */
#define SAKURAI 361

static int knockback_on;
static u32 knockback_seed;

void mu_knockback_rules(StartMeleeRules* rules)
{
    rules->x1C_pad[0] = KNOCKBACK_MAGIC;
}

int mu_knockback_rules_on(const StartMeleeRules* rules)
{
    return rules->x1C_pad[0] == KNOCKBACK_MAGIC;
}

void mu_knockback_match_start(const StartMeleeRules* rules)
{
    knockback_on = mu_knockback_rules_on(rules) && (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    knockback_seed = *HSD_RandSeedPtr;
}

/* Well-mixed bits (MurmurHash3's finish); the game's own generator is left alone. */
static u32 knockback_mix(u32 v)
{
    v ^= v >> 16;
    v *= 0x85EBCA6Bu;
    v ^= v >> 13;
    v *= 0xC2B2AE35u;
    return v ^ v >> 16;
}

static int knockback_drawn(u32 bits, int count)   /* 0 to count - 1 */
{
    return (int) ((bits >> 16) * (u32) count >> 16);
}

/* A hitbox's or a throw's angle, as its move sets it (ft/ftcoll.c ftColl_8007AC9C). */
int mu_knockback_angle(const Fighter* fp, int angle)
{
    u32 v;
    int kind;
    if (!knockback_on) {
        return angle;
    }
    kind = fp->kind == Ft_Kind_Nana ? Ft_Kind_Popo : fp->kind;
    v = knockback_mix(knockback_seed + 0x9E3779B9u);
    v = knockback_mix(v ^ (u32) (fp->player_idx << 24 | kind << 16 | (fp->motion_id & 0xFFFF)));
    kind = knockback_drawn(v, 100);
    v = knockback_mix(v + 0x9E3779B9u);
    if (kind < 60) {
        return 45 + knockback_drawn(v, 91);
    }
    if (kind < 75) {
        return 180 + knockback_drawn(v, 181);
    }
    return kind < 90 ? knockback_drawn(v, 361) : SAKURAI;
}
