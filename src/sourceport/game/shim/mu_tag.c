/* Tag Mode (a lobby room's game mode, the user, 2026-12-21; the Akaneia Build's Tag, from its 1.0.1 code ScMjTg.dat).
 *
 * - At Go one player is "it", at random, with Akaneia's arrow over them. Whoever "it" hits becomes "it"; a throw counts
 *   when it lets go, a pummel doesn't, nor does a projectile that can be both reflected and absorbed.
 * - A hidden timer of 8 to 30 seconds runs. When it ends, "it" blows up and loses a stock. The game stands still for a
 *   second, then everyone comes back from above, without the wait on the platform, and someone new is "it".
 * - "It" knocked out first: the same second, the same new start. The others' KOs are the game's own.
 *
 * Ours, against stalling (the user, 2026-12-22):
 * - Off the ground (in the air, on a ledge) a player's heat rises, shown as a pulsing tint from yellow to red like Roy's
 *   charge; at 6 seconds they blow up and lose a stock. On the ground it drains, twice as fast; it is never just cleared
 *   while they live. Hitstun, knockback, a grab or a throw (both sides) hold it still and hide the tint; so do climbing
 *   up from a ledge and the first drop into a life, until the player does something. "It" blowing up ends the round,
 *   others don't.
 * - The hidden timer waits while everyone "it" could tag is out or on the way back, so dying doesn't run it down.
 * - It ticks, faster the sooner someone blows up ("it" out of time, or anyone's heat); a siren in the last 1.5 seconds
 *   (tag_sound). While it sounds, whoever is about to blow up has Erase Data's warning mark over them (the user,
 *   2026-12-26), on "it" in the arrow's place. Sounds and looks only: nothing in the match depends on them.
 *
 * Akaneia's procs, their order and their random numbers are kept. The arrow slides to the next "it" in 10 frames.
 * The mode travels in the match's rules as War Mode does (mu_war.c), so replays and viewers play it. All state is this
 * file's statics: part of the rollback snapshots. Design: docs/tag-turbo-modes-2026-12-21.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/dvd.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/ef/eflib.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ft_0877.h>
#include <melee/ft/ft_0881.h>
#include <melee/ft/ft_0D31.h>
#include <melee/ft/ft_0D4D.h>
#include <melee/ft/kinds/ftCommon/forward.h>
#include <melee/ft/kinds/ftCommon/ftCo_09F7.h>
#include <melee/ft/kinds/ftCommon/ftCo_Fall.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/ground.h>
#include <melee/it/forward.h>
#include <melee/it/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbfile.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/mn/types.h>
#include <melee/pl/plbonuslib.h>
#include <melee/pl/player.h>
#include <melee/sc/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjobject.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_akaneia.h"

#define TAG_MAGIC 0x54414733u   /* "TAG3"; TAG1 had no heat, TAG2 filled it in grabs too */
#define TAG_PLAYERS 6
#define TAG_LEAST 480           /* the timer, in frames: 480 to 1799 */
#define TAG_SPREAD 1320
#define TAG_FREEZE 60
#define TAG_SLIDE 10
#define TAG_HEAT 720            /* full: 6 seconds off the ground at 2 a frame */
#define TAG_HEAT_UP 2
#define TAG_HEAT_DOWN 4
#define TAG_TICK_SFX 0xBB       /* the Home-Run Contest's distance going up (gm/gm_180A.c) */
#define TAG_SIREN_SFX 0xBC      /* the siren of Erase Data's "are you sure" (mn/mndatadel.c) */
#define TAG_SIREN_VOLUME 0x40   /* of 0x7F (the user, 2026-12-26: louder; it was 0x20, as Tennis Mode's still is) */
#define TAG_SIREN_TRACK 0x8A    /* the Home-Run Contest's own, free in a VS match: stops the siren alone */
#define TAG_STOP_SFX 0x83D61    /* on a track: stop what plays there (lb/lbaudio_ax.c) */
#define TAG_TICK_MOST 60        /* frames between ticks: a tenth of the time left, in these bounds */
#define TAG_TICK_LEAST 6
#define TAG_HEAT_HEARD 240      /* a heat with this many frames left or fewer ticks: a normal match stays below it */
#define TAG_SIREN 90            /* the siren's last frames before a blow-up */
#define TAG_SIREN_LONG 150      /* it runs about this long, then starts again if still needed */

#define TAG_PIECE_BEFORE 0x1080 /* how far the warning mark reaches in MnMaAll before and after its panel's first joint */
#define TAG_PIECE_AFTER 0x17E0
#define TAG_MARK_SIZE 3.0f
#define TAG_MARK_UP 2.5f         /* its lower edge where the arrow's tip is, off the fighter's head */

enum { TAG_WAIT, TAG_ON, TAG_FROZEN };
static int tag_on;
static u8 tag_state;
static u8 tag_dead;             /* "it" was knocked out, so the round's end takes no stock */
static s8 tag_it;
static s8 tag_slide;            /* the arrow's frames on its way to a new "it"; -1 there */
static int tag_timer;
static Fighter_GObj* tag_held;  /* whom "it" held last frame */
static Vec2 tag_arrow_at;
static HSD_JObj* tag_arrow;
static s16 tag_heat[TAG_PLAYERS];
static u8 tag_dropping[TAG_PLAYERS];  /* falling into a new life, nothing done yet */
static f32 tag_pulse[TAG_PLAYERS];   /* the tint's beat, 0 to 1; looks only */
static s16 tag_tick;            /* frames since the last tick */
static s16 tag_siren;           /* frames the siren has run; 0: silent */
static u8 tag_warned;           /* a bit for each player the siren is about */
static HSD_JObj* tag_mark[TAG_PLAYERS];   /* the warning mark over them */

/* The mark's model: the piece of MnMaAll it lies in, read off the disc once and kept. It is here and not in the port's work
 * memory (mu_work.h) because a display list and its points have to be in the game's first 64 MB. In no snapshot. */
static struct {
    _Alignas(32) u8 data[TAG_PIECE_BEFORE + TAG_PIECE_AFTER];
    _Alignas(32) HSD_ArchiveHeader header;
    HSD_Joint* joint;
    int read;
} mesh;
MU_EXCLUSIONS(tag, MU_EXCLUDE(mesh))

typedef struct { u32 at; } DISC_STRUCT TagWord;   /* a number in a file */

static int tag_mark_whole(HSD_Joint* j)   /* everything it draws was in the piece: this joint's, its children's, the next's */
{
    for (; j != NULL; j = DP(j->next)) {
        HSD_DObjDesc* d;
        for (d = DP(j->u.dobjdesc); d != NULL; d = DP(d->next)) {
            const HSD_MObjDesc* m = DP(d->mobjdesc);
            HSD_TObjDesc* t = m != NULL ? DP(m->texdesc) : NULL;
            HSD_PObjDesc* p = DP(d->pobjdesc);
            if (m == NULL || DP(m->mat) == NULL || p == NULL) {
                return 0;
            }
            if (t != NULL && (DP(t->imagedesc) == NULL || DP(DP(t->imagedesc)->image_ptr) == NULL)) {
                return 0;
            }
            for (; p != NULL; p = DP(p->next)) {
                HSD_VtxDescList* v = DP(p->verts);
                if (v == NULL || DP(p->display) == NULL) {
                    return 0;
                }
                for (; v->attr != GX_VA_NULL; v++) {
                    if (v->attr_type != GX_DIRECT && DP(v->vertex) == NULL) {
                        return 0;
                    }
                }
            }
        }
        if (!tag_mark_whole(DP(j->child))) {
            return 0;
        }
    }
    return 1;
}

/* Reads the piece, given the file's lists (its pointers' places, then its names), and makes its pointers addresses; one
 * that leads out of the piece becomes none. The file's data, and every offset in it, starts after its 32-byte header. */
static HSD_Joint* tag_mark_piece(int entry, const HSD_ArchiveHeader* h, const u8* lists)
{
    const TagWord* places = (const TagWord*) lists;
    const TagWord* names = places + h->nb_reloc;                  /* two words each: where, and its name */
    const char* text = (const char*) (names + 2 * (h->nb_public + h->nb_extern));
    HSD_Joint* j;
    u32 i, root = 0, from;
    for (i = 0; i < h->nb_public; i++) {
        if (strcmp(text + names[2 * i + 1].at, "MenMainWarCmn_Top_joint") == 0) {
            root = names[2 * i].at;
        }
    }
    if (root < TAG_PIECE_BEFORE || root + TAG_PIECE_AFTER > h->data_size) {
        return NULL;
    }
    from = (root - TAG_PIECE_BEFORE) & ~31u;
    lbFile_800161C4(entry, sizeof *h + from, (uintptr_t) mesh.data, sizeof mesh.data, 0x21, 1);
    for (i = 0; i < h->nb_reloc; i++) {
        const u32 at = places[i].at - from;
        if (at <= sizeof mesh.data - 4) {
            TagWord* w = (TagWord*) &mesh.data[at];
            const u32 to = w->at - from;
            w->at = to < sizeof mesh.data ? mu_addr32(&mesh.data[to]) : 0;
        }
    }
    DCFlushRange(mesh.data, sizeof mesh.data);
    j = DP(((HSD_Joint*) &mesh.data[root - from])->child);      /* 1, the panel */
    j = j != NULL ? DP(j->child) : NULL;                        /* 2, its words */
    j = j != NULL ? DP(j->next) : NULL;                         /* 8, the mark */
    if (j == NULL || DP(j->child) == NULL) {
        return NULL;
    }
    DISC_SET(j->next, NULL);   /* alone */
    return tag_mark_whole(j) ? j : NULL;
}

/* The mark of Erase Data's "are you sure" (mn/mndatadel.c): the badge, the 8th of its joints, with the sign on it. */
static HSD_Joint* tag_mark_joint(void)
{
    HSD_ArchiveHeader* const h = &mesh.header;
    int entry;
    size_t size;
    if (mesh.read) {
        return mesh.joint;
    }
    mesh.read = 1;
    entry = DVDConvertPathToEntrynum(lbFileGetFullName("MnMaAll"));
    size = entry != -1 ? lbFile_8001634C(entry) : 0;
    if (size > sizeof *h) {
        lbFile_800161C4(entry, 0, (uintptr_t) h, sizeof *h, 0x21, 1);
        if (h->file_size == size && h->data_size < size - sizeof *h) {
            const u32 from = OSRoundDown32B(sizeof *h + h->data_size);   /* the disc is read by 32 bytes */
            const size_t rest = OSRoundUp32B(size - from);
            u8* lists = HSD_MemAlloc(rest);   /* about 55 KB, given back at once */
            if (lists != NULL) {
                lbFile_800161C4(entry, from, (uintptr_t) lists, rest, 0x21, 1);
                mesh.joint = tag_mark_piece(entry, h, lists + (sizeof *h + h->data_size - from));
                HSD_Free(lists);
            }
        }
    }
    if (mesh.joint == NULL) {
        OSReport("Tag: no warning mark in MnMaAll: the arrow stays\n");
    }
    return mesh.joint;
}

void mu_tag_rules(StartMeleeRules* rules)
{
    rules->x1C_pad[0] = TAG_MAGIC;
}

void mu_tag_match_start(const StartMeleeRules* rules)
{
    tag_on = rules->x1C_pad[0] == TAG_MAGIC && (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    tag_state = TAG_WAIT;
    tag_dead = 0;
    tag_it = tag_slide = -1;
    tag_timer = 0;
    tag_held = NULL;
    tag_arrow_at.x = tag_arrow_at.y = 0.0f;
    tag_arrow = NULL;
    memset(tag_heat, 0, sizeof tag_heat);
    memset(tag_pulse, 0, sizeof tag_pulse);
    memset(tag_dropping, 0, sizeof tag_dropping);
    tag_tick = tag_siren = 0;
    tag_warned = 0;
    memset(tag_mark, 0, sizeof tag_mark);
}

int mu_tag_now(void)
{
    return tag_on;
}

static Fighter* tag_fighter(int slot, int sub)
{
    Fighter_GObj* gobj;
    if (Player_GetPlayerSlotType(slot) == Gm_PKind_NA) {
        return NULL;
    }
    gobj = Player_GetEntityAtIndex(slot, sub);
    return gobj != NULL ? GET_FIGHTER(gobj) : NULL;
}

/* Back from above: the platform brings them down and they fall at once, without the wait on it. */
static void tag_rebirth(Fighter_GObj* gobj)
{
    Fighter* fp = GET_FIGHTER(gobj);
    if (--fp->mv.co.common.x0 == 0) {
        ftCo_Fall_Enter(gobj);
    }
}

static void tag_items_frozen(int on)
{
    HSD_GObj* g;
    for (g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_ITEM]; g != NULL; g = g->next) {
        ((Item*) g->user_data)->xDC8_word.flags.xA = on;
    }
}

/* Looks only: 10 frames from the last "it" to the new one. */
static void tag_arrow_place(void)
{
    const Fighter* fp = GET_FIGHTER(Player_GetEntity(tag_it));
    HSD_JObj* bob = NULL;
    if (tag_slide < 0 || tag_slide >= TAG_SLIDE) {
        tag_arrow_at.x = fp->cur_pos.x;
        tag_arrow_at.y = fp->cur_pos.y;
    } else {
        const f32 k = (f32) ++tag_slide / (f32) TAG_SLIDE;
        tag_arrow_at.x += (fp->cur_pos.x - tag_arrow_at.x) * k;
        tag_arrow_at.y += (fp->cur_pos.y - tag_arrow_at.y) * k;
        if (tag_slide == TAG_SLIDE) {
            tag_slide = -1;
        }
    }
    if (tag_arrow == NULL) {
        return;
    }
    tag_arrow->translate.x = tag_arrow_at.x;
    tag_arrow->translate.y = tag_arrow_at.y;
    lb_80011E24(tag_arrow, &bob, 1, -1);
    if (bob != NULL) {
        bob->translate.y = fp->co_attrs.name_tag_height;   /* the fighter's height, where the name tag goes */
    }
    HSD_JObjSetMtxDirtySub(tag_arrow);
}

static void tag_show(HSD_JObj* jobj, int on)
{
    if (jobj != NULL && on) {
        HSD_JObjClearFlagsAll(jobj, JOBJ_HIDDEN);
    } else if (jobj != NULL) {
        HSD_JObjSetFlagsAll(jobj, JOBJ_HIDDEN);
    }
}

/* Looks only: the mark over whoever the siren is about, moving up and down with the arrow, whose place it takes on "it". */
static void tag_marks_place(void)
{
    f32 bob = 0.0f;
    HSD_JObj* arrow = NULL;
    int i;
    if (tag_arrow != NULL) {
        lb_80011E24(tag_arrow, &arrow, 2, -1);
        bob = arrow != NULL ? arrow->translate.y : 0.0f;
    }
    for (i = 0; i < TAG_PLAYERS; i++) {
        const int on = tag_state == TAG_ON && (tag_warned >> i & 1);
        HSD_JObj* mark = tag_mark[i];
        if (mark == NULL) {
            continue;
        }
        tag_show(mark, on);
        if (on) {
            const Fighter* fp = GET_FIGHTER(Player_GetEntity(i));
            HSD_JObj* sign = mark->child != NULL ? mark->child->next : NULL;   /* the panel's own arrow: not on the badge */
            mark->translate.x = i == tag_it ? tag_arrow_at.x : fp->cur_pos.x;
            mark->translate.y = (i == tag_it ? tag_arrow_at.y : fp->cur_pos.y) + fp->co_attrs.name_tag_height + bob +
                                  TAG_MARK_UP;
            tag_show(sign, 0);
            HSD_JObjSetScaleX(mark, TAG_MARK_SIZE);
            HSD_JObjSetScaleY(mark, TAG_MARK_SIZE);
            HSD_JObjSetMtxDirtySub(mark);
        }
    }
    tag_show(tag_arrow, tag_state == TAG_ON && !(tag_mark[(int) tag_it] != NULL && (tag_warned >> tag_it & 1)));
}

static void tag_round_start(void)
{
    s8 in[TAG_PLAYERS];
    int i, n = 0;
    s8 next;
    for (i = 0; i < TAG_PLAYERS; i++) {
        const Fighter* fp = Player_GetPlayerSlotType(i) != Gm_PKind_NA ? GET_FIGHTER(Player_GetEntity(i)) : NULL;
        if (fp != NULL && !fp->x221F_b1 && !fp->is_sleeping) {
            in[n++] = (s8) i;
        }
    }
    if (n == 0) {
        tag_state = TAG_WAIT;   /* nobody left to be "it": the match is over */
        return;
    }
    tag_state = TAG_ON;
    tag_timer = HSD_Randi(TAG_SPREAD) + TAG_LEAST;
    do {
        next = in[HSD_Randi(n)];
    } while (n > 1 && next == tag_it);
    tag_it = next;
    tag_held = NULL;
    tag_slide = -1;
    memset(tag_heat, 0, sizeof tag_heat);
    tag_warned = 0;
    tag_arrow_place();
    tag_marks_place();
}

static void tag_go(HSD_GObj* gobj)
{
    (void) gobj;
    if (tag_on) {
        tag_round_start();
    }
}

static void tag_siren_stop(void)
{
    if (tag_siren != 0) {
        lbAudioAx_80023870(TAG_STOP_SFX, 0, 0, TAG_SIREN_TRACK);
        tag_siren = 0;
    }
}

/* `left`: frames until the next blow-up as things go; `danger`: one is that close and nothing holds it back. */
static void tag_sound(int left, int danger)
{
    int every = left / 10;
    every = every > TAG_TICK_MOST ? TAG_TICK_MOST : every < TAG_TICK_LEAST ? TAG_TICK_LEAST : every;
    if (++tag_tick >= every) {
        tag_tick = 0;
        lbAudioAx_800237A8(TAG_TICK_SFX, 0x7F, 0x40);
    }
    if (!danger) {
        tag_siren_stop();
    } else {
        if (tag_siren == 0 || tag_siren > TAG_SIREN_LONG) {
            lbAudioAx_80023870(TAG_SIREN_SFX, TAG_SIREN_VOLUME, 0x40, TAG_SIREN_TRACK);
            tag_siren = 0;
        }
        tag_siren++;
    }
}

static void tag_freeze(void)
{
    int i, sub;
    tag_siren_stop();
    tag_state = TAG_FROZEN;
    tag_timer = TAG_FREEZE;
    for (i = 0; i < TAG_PLAYERS; i++) {
        for (sub = 0; sub < 2; sub++) {
            Fighter* fp = tag_fighter(i, sub);
            if (fp == NULL || fp->is_sleeping) {
                continue;
            }
            fp->dmg.x1958 = 0.0f;
            fp->dmg.x195c_hitlag_frames = 0.0f;
            fp->x2219_b1 = true;
            fp->x2219_b5 = true;
            if (!fp->x221F_b1) {
                efLib_PauseAll(fp->gobj);
            }
        }
    }
    tag_items_frozen(1);
    tag_warned = 0;
    tag_marks_place();   /* the arrow too: none of them while it stands still */
}

/* The freeze is over: "it" pays, and everyone starts again. */
static void tag_thaw(void)
{
    int i, sub, left = 0;
    if (!tag_dead) {
        ftCo_800D34E0(Player_GetEntity(tag_it));
    }
    for (i = 0; i < TAG_PLAYERS; i++) {
        left += Player_GetPlayerSlotType(i) != Gm_PKind_NA && Player_GetStocks(i) > 0;
    }
    if (gm_8016B094() && left <= 1) {
        tag_state = TAG_WAIT;   /* the match is over */
        return;
    }
    for (i = 0; i < TAG_PLAYERS; i++) {
        for (sub = 0; sub < 2; sub++) {
            Fighter* fp = tag_fighter(i, sub);
            if (fp == NULL || fp->is_sleeping) {
                continue;
            }
            ftCo_800D4F24(fp->gobj, fp->is_sub_fighter);
            gm_80167320(fp->player_idx, fp->is_sub_fighter);
            fp->anim_cb = tag_rebirth;
        }
    }
    tag_items_frozen(0);
    tag_round_start();
}

/* Priority 22, late in the frame. */
static void tag_think(HSD_GObj* gobj)
{
    int i;
    for (i = 0; i < TAG_PLAYERS; i++) {
        Fighter_GObj* f = Player_GetEntity(i);
        if (f != NULL) {
            GET_FIGHTER(f)->x221F_b2 = true;   /* no name tag over a fighter: the arrow's place */
        }
    }
    if (tag_state == TAG_ON) {
        tag_arrow_place();
        if (tag_arrow != NULL) {
            HSD_JObjAnimAll(tag_arrow);
        }
        tag_marks_place();
    } else if (tag_state == TAG_FROZEN && --tag_timer == 0) {
        tag_thaw();
    }
    (void) gobj;
}

static void tag_time_up(Fighter* fp)
{
    Vec3 at = { 0.0f, 0.0f, 0.0f }, spread = { 0.0f, 0.0f, 0.0f };
    tag_dead = 0;
    ftCo_8009F834(fp->gobj, 435, 3, 0, 0, &at, &spread, 0.0f);
    ftCo_800D331C(fp->gobj);
    Fighter_ChangeMotionState(fp->gobj, ftCo_MS_DeadDown, 0, 0.0f, 1.0f, 0.0f, NULL);
    fp->invisible = true;
    Camera_RequestQuake(4, NULL);
    ft_800881D8(fp, DP(fp->ft_data->x4C_sfx)->x4, 127, 64);
    ft_PlaySFX(fp, 97, 127, 64);
    tag_freeze();
}

/* Someone other than "it" blows up: the game's own KO (ft_0D31.c enterDead) with the explosion where they are, in place
 * of the blast line's. The match goes on. */
static void tag_burst(Fighter* fp)
{
    Vec3 at = { 0.0f, 0.0f, 0.0f }, spread = { 0.0f, 0.0f, 0.0f };
    FtSFX* sfx = DP(fp->ft_data->x4C_sfx);
    ftCo_8009F834(fp->gobj, 435, 3, 0, 0, &at, &spread, 0.0f);
    ftCo_800D331C(fp->gobj);
    fp->mv.co.unk_800D3680.x40 = p_ftCommonData->x500;
    Fighter_ChangeMotionState(fp->gobj, ftCo_MS_DeadDown, 0, 0.0f, 1.0f, 0.0f, NULL);
    if (fp->x221D_b6) {
        ft_800880D8(fp);
        fp->x2004 = 0;
    }
    fp->x2219_b1 = true;
    fp->x221E_b1 = true;
    fp->x221E_b2 = true;
    pl_8003DF44(fp->player_idx, fp->is_sub_fighter);
    fp->invisible = true;
    fp->x221F_b1 = true;
    Camera_RequestQuake(QuakeKind_Large, &fp->cur_pos);
    ftCo_800D35FC(fp);
    ftCo_800D34E0(fp->gobj);
    ft_80088C5C(fp->gobj);
    ftCo_800D38B8(fp, sfx->x4);
    ftCo_800D38B8(fp, sfx->x8);
    ft_PlaySFX(fp, 97, 127, 64);
    ft_8008805C(fp, 97);
}

/* Knocked away, or in a grab or throw on either side: not stalling. */
static int tag_helpless(const Fighter* fp)
{
    const int m = fp->motion_id;
    return fp->x221C_b6 || fp->victim_gobj != NULL ||   /* hitstun; holding someone or held */
           (m >= ftCo_MS_ThrowF && m <= ftCo_MS_ThrowLw) ||
           (m >= ftCo_MS_DamageHi1 && m <= ftCo_MS_DamageFlyRoll) || m == ftCo_MS_DamageFall ||
           m == ftCo_MS_ItemParasolDamageFall || m == ftCo_MS_DamageScrew || m == ftCo_MS_DamageScrewAir ||
           (m >= ftCo_MS_ShieldBreakFly && m <= ftCo_MS_Furafura) ||
           (m >= ftCo_MS_CapturePulledHi && m <= ftCo_MS_CaptureFoot) ||
           (m >= ftCo_MS_ThrownF && m <= ftCo_MS_ThrownlwWomen) ||
           (m >= ftCo_MS_FlyReflectWall && m <= ftCo_MS_StopCeil) ||
           (m >= ftCo_MS_ShoulderedWait && m <= ftCo_MS_ThrownMewtwoAir) ||
           (m >= ftCo_MS_DamageIce && m <= ftCo_MS_ThrownCrazyHand);
}

/* A living player's heat this frame; 1: full. */
static int tag_heat_step(int slot, const Fighter* fp)
{
    s16* heat = &tag_heat[slot];
    const int m = fp->motion_id;
    if (m <= ftCo_MS_RebirthWait) {   /* out, or on the way back */
        *heat = 0;
        tag_dropping[slot] = m >= ftCo_MS_Rebirth;
        return 0;
    }
    if (m < ftCo_MS_Fall || m > ftCo_MS_FallB) {
        tag_dropping[slot] = 0;
    }
    if (tag_dropping[slot] || fp->x2219_b5 || tag_helpless(fp) ||   /* x2219_b5: hitlag */
        (m >= ftCo_MS_CliffClimbSlow && m <= ftCo_MS_CliffEscapeQuick)) {
        return 0;
    }
    if (fp->ground_or_air == GA_Ground) {
        *heat = *heat > TAG_HEAT_DOWN ? *heat - TAG_HEAT_DOWN : 0;
    } else {
        *heat += TAG_HEAT_UP;
    }
    return *heat >= TAG_HEAT;
}

/* The tint, not while the player is knocked away or in a grab; laid over the game's own when none of its stronger ones
 * (a hit's flash, invincibility) shows. Drawing only:
 * the fighter's state isn't touched. */
struct ColorOverlay* mu_tag_overlay(const Fighter* fp, struct ColorOverlay* game)
{
    static ColorOverlay shown[TAG_PLAYERS][2];
    ColorOverlay* c;
    f32 k, beat;
    if (!tag_on || tag_heat[fp->player_idx] == 0 || game != &fp->x488 || tag_helpless(fp)) {
        return game;
    }
    c = &shown[fp->player_idx][fp->is_sub_fighter];
    k = (f32) tag_heat[fp->player_idx] / (f32) TAG_HEAT;
    beat = tag_pulse[fp->player_idx] * 2.0f - 1.0f;
    beat = 0.55f + 0.45f * (beat < 0.0f ? -beat : beat);
    *c = *game;
    c->x7C_color_enable = true;
    c->x2C_hex.r = 255;
    c->x2C_hex.g = (u8) (225.0f * (1.0f - k));
    c->x2C_hex.b = 0;
    c->x2C_hex.a = (u8) ((60.0f + 140.0f * k) * beat * (k < 0.15f ? k / 0.15f : 1.0f));
    return c;
}

/* What "it" hit this frame, when that passes the tag on. */
static int tag_passes(const Fighter* fp, const Fighter* victim)
{
    const HSD_GObj* from = victim->dmg.x1868_source;
    if (tag_held != NULL) {
        return 1;   /* let go of: a throw */
    }
    if (fp->x1064_thrownHitbox.owner != NULL || from == NULL || fp->x2068_attackID == 50 || fp->x2068_attackID == 51) {
        return 0;   /* a thrown body's hit; a pummel */
    }
    if (from->classifier == HSD_GOBJ_CLASS_FIGHTER) {
        return 1;
    }
    return from->classifier == HSD_GOBJ_CLASS_ITEM && from->user_data != NULL && mu_item_strikes(from->user_data);
}

/* An item's live hit that is no projectile's: one of its hitboxes cannot be both reflected and absorbed. */
int mu_item_strikes(const void* item)
{
    const Item* ip = item;
    int i;
    for (i = 0; i < 4; i++) {
        const HitCapsule* h = &ip->x5D4_hitboxes[i].hit;
        if (h->state != HitCapsule_Disabled && !(h->x41_b7 && h->x42_b4)) {
            return 1;
        }
    }
    return 0;
}

/* Priority 14, after the frame's hits. */
static void tag_check(HSD_GObj* gobj)
{
    Fighter_GObj* it_gobj;
    Fighter* fp;
    Fighter_GObj* hit;
    int i, sub, full = 0, near = 0, counts, left;
    u8 danger = 0;
    (void) gobj;
    if (tag_state != TAG_ON) {
        tag_siren_stop();
        return;
    }
    it_gobj = Player_GetEntity(tag_it);
    fp = GET_FIGHTER(it_gobj);
    left = tag_timer;
    for (i = 0; i < TAG_PLAYERS; i++) {
        Fighter* one;
        if (Player_GetPlayerSlotType(i) == Gm_PKind_NA) {
            continue;
        }
        one = GET_FIGHTER(Player_GetEntity(i));   /* the one in play: Zelda or Sheik, Popo of the two */
        near |= i != tag_it && one->motion_id > ftCo_MS_RebirthWait;
        if (tag_heat_step(i, one)) {
            if (i == tag_it) {
                full = 1;
            } else {
                tag_heat[i] = 0;
                tag_burst(one);
            }
        } else if (tag_heat[i] > 0) {
            const int soon = (TAG_HEAT - tag_heat[i]) / TAG_HEAT_UP;
            if (soon <= TAG_HEAT_HEARD && soon < left) {
                left = soon;
            }
            if (soon <= TAG_SIREN && one->ground_or_air == GA_Air && !tag_helpless(one)) {
                danger |= (u8) (1 << i);
            }
        }
        tag_pulse[i] += 0.025f + 0.075f * (f32) tag_heat[i] / (f32) TAG_HEAT;   /* 40 frames a beat, down to 10 */
        if (tag_pulse[i] >= 1.0f) {
            tag_pulse[i] -= 1.0f;
        }
    }
    /* Nobody to tag: the timer waits, but not in a round's own first second, when "it" comes down too. */
    counts = near || fp->motion_id <= ftCo_MS_RebirthWait;
    if (full || (counts && --tag_timer <= 0)) {
        tag_time_up(fp);
        return;
    }
    if (counts && tag_timer <= TAG_SIREN) {
        danger |= (u8) (1 << tag_it);
    }
    tag_sound(left, danger != 0);
    tag_warned = danger;
    for (i = 0; i < TAG_PLAYERS; i++) {
        for (sub = 0; sub < 2; sub++) {
            Fighter* back = tag_fighter(i, sub);
            if (back != NULL && !back->is_sleeping && back->motion_id == ftCo_MS_Rebirth) {
                back->anim_cb = tag_rebirth;
            }
        }
    }
    if (fp->x2219_b1 && fp->motion_id != ftCo_MS_Rebirth && fp->motion_id != ftCo_MS_RebirthWait) {
        tag_dead = 1;   /* "it" is out already */
        if (fp->motion_id >= ftCo_MS_DeadUpStar && fp->motion_id <= ftCo_MS_DeadUpFall) {
            ftCo_800D3E40(it_gobj);   /* no long flight: gone now */
        }
        tag_freeze();
        tag_held = fp->x1A5C;
        return;
    }
    hit = fp->x2094;
    if (hit != NULL && fp->x1A5C == NULL && !fp->x221C_b6) {
        Fighter* victim = GET_FIGHTER(hit);
        fp->x2094 = NULL;
        if (tag_passes(fp, victim)) {
            if (counts && tag_timer <= TAG_SIREN) {   /* the warning goes with it */
                tag_warned = (u8) ((tag_warned & ~(1 << tag_it)) | 1 << victim->player_idx);
            }
            tag_it = (s8) victim->player_idx;
            tag_slide = 0;
            Ground_801C53EC(303);
            victim->x2094 = NULL;
            fp = victim;
        }
    }
    tag_held = fp->x1A5C;
}

/* The match's fighters are made. */
void mu_tag_spawned(void)
{
    HSD_GObj* gobj;
    DISC_PTR(DynamicModelDesc)* models;
    mu_hill_spawned();   /* King of the Hill's, which has no line of its own in gm/gmvs.c */
    if (!tag_on) {
        return;
    }
    gobj = GObj_Create(3, 5, 0);
    GObj_SetupGXLink(gobj, HSD_GObj_JObjCallback, 3, 0);
    HSD_GObj_SetupProc(gobj, tag_think, 22);
    HSD_GObj_SetupProc(gobj, tag_check, 14);
    models = mu_akaneia_art(AK_TAG);
    if (models != NULL) {
        DynamicModelDesc* md = DP(models[0]);
        tag_arrow = HSD_JObjLoadJoint(DP(md->joint));
        HSD_GObjObject_80390A70(gobj, HSD_GObj_JObjKind, tag_arrow);
        gm_8016895C(tag_arrow, md, 0);
        HSD_JObjReqAnimAll(tag_arrow, 0.0f);
        HSD_JObjSetFlagsAll(tag_arrow, JOBJ_HIDDEN);
    }
    if (tag_mark_joint() != NULL) {
        int i;
        for (i = 0; i < TAG_PLAYERS; i++) {
            HSD_GObj* g;
            if (Player_GetPlayerSlotType(i) == Gm_PKind_NA) {
                continue;
            }
            g = GObj_Create(3, 5, 0);
            GObj_SetupGXLink(g, HSD_GObj_JObjCallback, 3, 0);
            tag_mark[i] = HSD_JObjLoadJoint(mesh.joint);
            HSD_GObjObject_80390A70(g, HSD_GObj_JObjKind, tag_mark[i]);
            /* Until Go it is drawn, too small to see: its shaders are there when the warning comes. */
            HSD_JObjSetScaleX(tag_mark[i], 0.001f);
            HSD_JObjSetScaleY(tag_mark[i], 0.001f);
        }
    }
    Ground_801C10B8(gobj, tag_go);
}
