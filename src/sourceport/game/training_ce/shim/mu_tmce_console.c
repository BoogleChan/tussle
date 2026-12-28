/* Training Mode CE, native build: a console savestate's structs, made native.
 *
 * TM-CE's savestates are the game's own structs as they are in memory. A recording exported on a console (or in
 * Dolphin) holds them big-endian with 4-byte pointers and the console compiler's bitfields; here the same structs are
 * little-endian with 8-byte pointers. The tables (mu_tmce_console_tables.inc, made from this library's debug info by
 * tools/tmce/gen_console_tables.py) say where each field is on both sides and how it is stored.
 *
 * The pointers a savestate means to keep are ids already (savestate_v1.c, savestate_v2.c); src/rec_console.c copies
 * those. The rest are the console's own addresses: see MuTmceConsoleFrom for what each becomes. */
#include <mu_native.h>
#include <mu_tmce_console.h>

#include <string.h>

#include <dolphin/os.h>
#include <melee/ft/fighter.h>
#include <melee/ft/forward.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/types.h>
#include <melee/ft/kinds/ftCaptain/forward.h>
#include <melee/ft/kinds/ftCommon/forward.h>
#include <melee/ft/kinds/ftFox/forward.h>
#include <melee/ft/kinds/ftKirby/forward.h>
#include <melee/ft/kinds/ftMewtwo/forward.h>
#include <melee/ft/kinds/ftPopo/forward.h>
#include <melee/ft/kinds/ftYoshi/forward.h>
#include <melee/it/forward.h>
#include <melee/it/it_279C.h>
#include <melee/it/it_3F14.h>
#include <melee/it/it_3F2F.h>
#include <melee/it/item.h>
#include <melee/it/types.h>
#include <melee/lb/types.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/gobj.h>

void* mu_training_ce_console_function(unsigned address); /* shim/mu_training_ce_host.c */

typedef enum ConKind {
    CON_END,
    CON_RAW,   /* bytes, or a field the native build keeps big-endian: as they are */
    CON_REV,   /* a byte of eight one-bit fields: the console's first is the top bit */
    CON_SW2,
    CON_SW4,
    CON_SW8,
    CON_WIDE,  /* 4 bytes on the console, 8 here */
    CON_BITLE, /* a bitfield; places are bits */
    CON_BITBE,
    CON_FN,
    CON_JOBJ,
    CON_OBJ,
    CON_PTR,
    CON_DISC,  /* a pointer kept as 4 bytes here too */
    CON_OWNER, /* HitCapsule: an owner, or a flag in the first byte */
    CON_ECB,   /* ECBSource: joints, or five floats, by the kind before it */
} ConKind;

typedef struct ConRow {
    u32 c, n;
    u16 count;
    u8 kind, bits;
} ConRow;

#include "mu_tmce_console_tables.inc"

static u32 be32(const u8* p)
{
    return ((u32) p[0] << 24) | ((u32) p[1] << 16) | ((u32) p[2] << 8) | p[3];
}

static bool is_heap(u32 word)
{
    return word >= 0x80000000U && word < 0x81800000U;
}

void* mu_tmce_console_function(unsigned address)
{
    return address >= 0x80003100U && address < 0x803B7240U && (address & 3) == 0
               ? mu_training_ce_console_function(address)
               : NULL;
}

/* console size, native size of one element */
static const u8 sizes[][2] = {
    [CON_RAW] = { 1, 1 },  [CON_REV] = { 1, 1 },  [CON_SW2] = { 2, 2 },    [CON_SW4] = { 4, 4 },
    [CON_SW8] = { 8, 8 },  [CON_WIDE] = { 4, 8 }, [CON_FN] = { 4, 8 },     [CON_JOBJ] = { 4, 8 },
    [CON_OBJ] = { 4, 8 },  [CON_PTR] = { 4, 8 },  [CON_DISC] = { 4, 4 },   [CON_OWNER] = { 4, 8 },
    [CON_ECB] = { 28, 56 },
};

static void put_ptr(u8* dst, const void* p)
{
    memcpy(dst, &p, sizeof(p));
}

static void copy_bits(const ConRow* row, const u8* src, u32 coff, u32 clen, u8* dst, u32 noff, u32 dlen)
{
    u32 value = 0, i;
    if (row->c < coff * 8 || row->c + row->bits > (coff + clen) * 8) {
        return;
    }
    for (i = 0; i < row->bits; i++) {
        u32 b = row->c - coff * 8 + i;
        value = (value << 1) | ((src[b / 8] >> (7 - b % 8)) & 1);
    }
    if (row->n < noff * 8 || row->n + row->bits > (noff + dlen) * 8) {
        return;
    }
    for (i = 0; i < row->bits; i++) {
        u32 b = row->n - noff * 8 + i;
        u32 bit = row->kind == CON_BITLE ? (value >> i) & 1 : (value >> (row->bits - 1 - i)) & 1;
        u8 mask = row->kind == CON_BITLE ? 1 << (b % 8) : 0x80 >> (b % 8);
        dst[b / 8] = bit ? dst[b / 8] | mask : dst[b / 8] & ~mask;
    }
}

static void copy_rows(const ConRow* row, const u8* src, u32 coff, u32 clen, u8* dst, u32 noff, u32 dlen,
                      MuTmceConsoleFrom* from)
{
    for (; row->kind != CON_END; row++) {
        u32 i, k, cs, ns;
        if (row->kind == CON_BITLE || row->kind == CON_BITBE) {
            copy_bits(row, src, coff, clen, dst, noff, dlen);
            continue;
        }
        cs = sizes[row->kind][0];
        ns = sizes[row->kind][1];
        if (row->c + row->count * cs <= coff || row->c >= coff + clen) {
            continue;
        }
        for (i = 0; i < row->count; i++) {
            u32 c = row->c + i * cs, n = row->n + i * ns, word;
            const u8* s;
            const u8* live;
            u8* d;
            if (c < coff || c + cs > coff + clen || n < noff || n + ns > noff + dlen) {
                continue;
            }
            s = src + (c - coff);
            d = dst + (n - noff);
            live = from->live != NULL ? from->live + n : NULL;
            switch (row->kind) {
            case CON_RAW:
                *d = *s;
                break;
            case CON_REV:
                for (*d = 0, k = 0; k < 8; k++) {
                    *d |= ((*s >> k) & 1) << (7 - k);
                }
                break;
            case CON_SW2:
            case CON_SW4:
            case CON_SW8:
                for (k = 0; k < cs; k++) {
                    d[k] = s[cs - 1 - k];
                }
                break;
            case CON_WIDE:
                word = be32(s);
                put_ptr(d, (void*) (uintptr_t) word);
                break;
            case CON_FN: {
                void* fn = NULL;
                word = be32(s);
                if (word != 0) {
                    fn = mu_tmce_console_function(word);
                    if (fn == NULL) {
                        from->unresolved++;
                        if (live != NULL) {
                            memcpy(&fn, live, sizeof(fn));
                        }
                    }
                }
                put_ptr(d, fn);
                break;
            }
            case CON_JOBJ:
            case CON_PTR: {
                void* p = NULL;
                if (be32(s) != 0) {
                    if (live != NULL) {
                        memcpy(&p, live, sizeof(p));
                    }
                    if (p == NULL && row->kind == CON_JOBJ && is_heap(be32(s))) {
                        p = from->joint;
                    }
                }
                put_ptr(d, p);
                break;
            }
            case CON_DISC:
                memset(d, 0, 4);
                if (be32(s) != 0 && live != NULL) {
                    memcpy(d, live, 4);
                }
                break;
            case CON_OWNER:
                put_ptr(d, NULL);
                if (!is_heap(be32(s))) {
                    *d = *s;
                }
                break;
            case CON_ECB:
                memset(d, 0, ns);
                if (c >= coff + 4 && be32(s - 4) != ECBSource_JObj) {
                    for (k = 0; k < 20; k++) { /* up, down, front, back, angle */
                        d[k] = s[(k & ~3U) + 3 - (k & 3)];
                    }
                }
                break;
            default: /* CON_OBJ */
                put_ptr(d, NULL);
                break;
            }
        }
    }
}

void mu_tmce_console_copy(int what, const u8* src, unsigned coff, unsigned clen, u8* dst, unsigned noff, unsigned dlen,
                          MuTmceConsoleFrom* from)
{
    static const ConRow* const tables[] = { con_fighter, con_item, con_player, con_itemlink, con_camera };
    if (from->live != NULL) {
        memcpy(dst, from->live + noff, dlen); /* what the savestate has no copy of stays as it is */
    } else {
        memset(dst, 0, dlen);
    }
    copy_rows(tables[what], src, coff, clen, dst, noff, dlen, from);
}

/* ---- the variable blocks ---- */

static const ConRow* fighter_var_rows(int kind)
{
    switch (kind) {
    case Ft_Kind_Mario:
    case Ft_Kind_DrMario:
        return con_u_mr;
    case Ft_Kind_Fox:
    case Ft_Kind_Falco:
        return con_u_fx;
    case Ft_Kind_Captain:
    case Ft_Kind_Ganon:
        return con_u_ca;
    case Ft_Kind_Donkey:
        return con_u_dk;
    case Ft_Kind_Kirby:
        return con_u_kb;
    case Ft_Kind_Koopa:
    case Ft_Kind_GKoops:
        return con_u_kp;
    case Ft_Kind_Link:
    case Ft_Kind_CLink:
        return con_u_lk;
    case Ft_Kind_Seak:
        return con_u_sk;
    case Ft_Kind_Ness:
        return con_u_ns;
    case Ft_Kind_Peach:
        return con_u_pe;
    case Ft_Kind_Popo:
    case Ft_Kind_Nana:
        return con_u_pp;
    case Ft_Kind_Pikachu:
    case Ft_Kind_Pichu:
        return con_u_pk;
    case Ft_Kind_Samus:
        return con_u_ss;
    case Ft_Kind_Yoshi:
        return con_u_ys;
    case Ft_Kind_Purin:
        return con_u_pr;
    case Ft_Kind_Mewtwo:
        return con_u_mt;
    case Ft_Kind_Luigi:
        return con_u_lg;
    case Ft_Kind_Mars:
    case Ft_Kind_Emblem:
        return con_u_ms;
    case Ft_Kind_Zelda:
        return con_u_zd;
    case Ft_Kind_GameWatch:
        return con_u_gw;
    case Ft_Kind_MasterH:
    case Ft_Kind_CrezyH:
        return con_u_mh;
    case Ft_Kind_Boy:
    case Ft_Kind_Girl:
        return con_u_bo;
    case Ft_Kind_Sandbag:
        return con_u_sb;
    }
    return NULL;
}

#define IN(first, last) (state >= (first) && state <= (last))

/* Motion variables are 4-byte words in nearly every state; these are the states whose are not. */
static const ConRow* state_var_rows(int kind, int state)
{
    if (state < ftCo_MS_Count) {
        if (IN(ftCo_MS_DamageHi1, ftCo_MS_DamageFlyRoll) || IN(ftCo_MS_FlyReflectWall, ftCo_MS_FlyReflectCeil)) {
            return con_mv_co_damage;
        }
        if (state == ftCo_MS_DownSpotU || state == ftCo_MS_DownSpotD) {
            return con_mv_co_downspot;
        }
        if (IN(ftCo_MS_CatchPull, ftCo_MS_CatchAttack) && state != ftCo_MS_CatchDash) {
            return con_mv_co_capturedamage;
        }
        if (state == ftCo_MS_CaptureWaitHi || state == ftCo_MS_CaptureWaitLw) {
            return con_mv_co_capturewait;
        }
        if (IN(ftCo_MS_ThrownF, ftCo_MS_ThrownlwWomen) || IN(ftCo_MS_ThrownFF, ftCo_MS_ThrownFLw)) {
            return con_mv_co_thrown;
        }
        if (IN(ftCo_MS_ThrownKirbyStar, ftCo_MS_ThrownKirby)) {
            return con_mv_co_thrownkirby;
        }
        if (state == ftCo_MS_DamageIce) {
            return con_mv_co_damageice;
        }
        if (state == ftCo_MS_DownReflect) {
            return con_mv_co_downreflect;
        }
        if (state == ftCo_MS_Barrel) {
            return con_mv_co_barrel;
        }
        return NULL;
    }
    switch (kind) {
    case Ft_Kind_Captain:
    case Ft_Kind_Ganon:
        if (IN(ftCa_MS_SpecialHi, ftCa_MS_SpecialHiThrow) || state == ftCa_MS_SpecialHiThrow1) {
            return con_mv_ca_specialhi;
        }
        if (IN(ftCa_MS_SpecialLw, ftCa_MS_SpecialLwEndAir)) {
            return con_mv_ca_speciallw;
        }
        break;
    case Ft_Kind_Fox:
    case Ft_Kind_Falco:
        if (IN(ftFx_MS_SpecialSStart, ftFx_MS_SpecialAirSEnd)) {
            return con_mv_fx_SpecialS;
        }
        break;
    case Ft_Kind_Kirby:
        if (IN(ftKb_MS_SpecialLw1, ftKb_MS_SpecialAirLwEnd)) {
            return con_mv_kb_speciallw;
        }
        break;
    case Ft_Kind_Mewtwo:
        if (IN(ftMt_MS_SpecialS, ftMt_MS_SpecialAirS)) {
            return con_mv_mt_SpecialS;
        }
        break;
    case Ft_Kind_Popo:
    case Ft_Kind_Nana:
        if (IN(ftPp_MS_SpecialS1, ftPp_MS_SpecialAirS2)) {
            return con_mv_pp_specials;
        }
        if (IN(ftPp_MS_SpecialLw, ftPp_MS_SpecialAirLw)) {
            return con_mv_pp_speciallw;
        }
        break;
    case Ft_Kind_Yoshi:
        if (IN(ftYs_MS_SpecialN1, ftYs_MS_SpecialAirN2_1)) {
            return con_mv_ys_specialn;
        }
        break;
    }
    return NULL;
}

/* The states that keep a function in a word of their motion variables (MV_SETPTR): the first, and the second too. */
static int state_var_functions(int state)
{
    return IN(ftCo_MS_KinokoGiantStart, ftCo_MS_KinokoSmallEndAir) ? 2 : 0;
}

/* Which view of the item variables each kind's own code uses (its logic table's functions). */
static const ConRow* item_var_rows(int kind)
{
    switch (kind) {
#define V(k, view)                                                                                                     \
    case k:                                                                                                            \
        return con_iv_##view;
#include "mu_tmce_console_items.inc"
#undef V
    }
    return NULL;
}

void mu_tmce_console_vars(int what, int kind, int state, const u8* src, unsigned clen, u8* dst, unsigned dlen,
                          MuTmceConsoleFrom* from, const u8* ids, u8* ids_out, unsigned id_count)
{
    const ConRow* rows = what == MU_CON_FIGHTER_VAR ? fighter_var_rows(kind)
                         : what == MU_CON_STATE_VAR ? state_var_rows(kind, state)
                                                    : item_var_rows(kind);
    unsigned i, out = 0;

    memset(dst, 0, dlen);
    if (what != MU_CON_FIGHTER_VAR && (what == MU_CON_STATE_VAR || rows == NULL)) {
        for (i = 0; i + 4 <= clen && i + 4 <= dlen; i += 4) {
            u32 word = be32(src + i);
            memcpy(dst + i, &word, 4);
        }
    }
    if (rows != NULL) {
        copy_rows(rows, src, 0, clen, dst, 0, dlen, from);
    }
    if (what == MU_CON_STATE_VAR) {
        for (i = 0; (int) i < state_var_functions(state); i++) {
            u32 word = MU_ADDR32(mu_tmce_console_function(be32(src + i * 4)));
            memcpy(dst + i * 4, &word, 4);
        }
    }

    if (ids_out != NULL) {
        memset(ids_out, 0, id_count);
    }
    for (i = 0; ids != NULL && i < id_count && (ids[i] & 0x80); i++) {
        u32 c = (ids[i] & 0x7F) * 4;
        const ConRow* row;
        if (c + 4 > clen) {
            continue;
        }
        for (row = rows; row != NULL && row->kind != CON_END; row++) {
            if (row->c == c && (row->kind == CON_OBJ || row->kind == CON_PTR)) {
                break;
            }
        }
        if (row == NULL || row->kind == CON_END) {
            /* not a pointer in this state (a leftover from the last one): nothing here reads it as one */
            if (c + 4 <= dlen && (rows == NULL || what == MU_CON_STATE_VAR)) {
                memset(dst + c, 0, 4);
            }
            continue;
        }
        if (row->n % 8 == 0 && row->n + 8 <= dlen) {
            memset(dst + row->n, 0, 8);
            memcpy(dst + row->n, src + c, 4); /* IDInfo: four bytes, the same here */
            ids_out[out++] = 1 | (u8) (row->n / 8 << 1);
        }
    }
}

/* ---- what the tables cannot say ---- */

void* mu_tmce_console_fighter_joint(void* fighter)
{
    Fighter* fp = fighter; /* the joint the game holds a grabbed fighter by (ftCo_CatchPull.c) */
    return fp->parts[DP(fp->ft_data->x8)->x11].joint;
}

int mu_tmce_console_state_ok(void* fighter, int state)
{
    return state >= 0 && state < ftCo_MS_Count + 0x100 && ((Fighter*) fighter)->x20_actionStateList != NULL;
}

/* A colour overlay runs a script on the disc by a pointer into it. Which animation it is is kept by number, so it
 * starts again from the top. */
static void restart_overlay(ColorOverlay* co, Fighter_804D653C_t* list, int count)
{
    int id = co->x28_colanim.i;
    s32 left = co->x4_pri;
    if (id > 0 && id < count && list != NULL) {
        memset(co, 0, sizeof(*co));
        co->x28_colanim.i = id;
        co->x4_pri = left;
        co->x8_ptr1 = DP(list[id].unk);
    } else {
        memset(co, 0, sizeof(*co));
    }
}

void mu_tmce_console_fighter_fix(void* fighter, int state, const u8* console_cb, void* cb, void* cpu, void* color)
{
    Fighter* fp = fighter;
    ColorOverlay* overlays = color;
    const u32 first = offsetof(Fighter, grab_cb);
    int i;

    if (cb != NULL && mu_tmce_console_state_ok(fp, state)) {
        /* the state's own five, when this build has no function for the console's address */
        MotionState* ms = state >= fp->x18 ? &fp->x20_actionStateList[state - fp->x18] : &fp->x1C_actionStateList[state];
#define STATE_CB(field, c, native)                                                                                     \
    {                                                                                                                  \
        u32 word = be32(console_cb + ((c) - 0x2190));                                                                  \
        void* fn = word != 0 && mu_tmce_console_function(word) == NULL ? (void*) ms->native : NULL;                    \
        if (fn != NULL) {                                                                                              \
            put_ptr((u8*) cb + (offsetof(Fighter, field) - first), fn);                                                \
        }                                                                                                              \
    }
        STATE_CB(input_cb, 0x219C, input_cb)
        STATE_CB(anim_cb, 0x21A0, anim_cb)
        STATE_CB(phys_cb, 0x21A4, phys_cb)
        STATE_CB(coll_cb, 0x21A8, coll_cb)
        STATE_CB(cam_cb, 0x21AC, cam_cb)
#undef STATE_CB
    }
    if (cpu != NULL) {
        /* the CPU's input script: positions in its own buffer; none is running */
        const u32 base = offsetof(Fighter, cpu);
        put_ptr((u8*) cpu + (offsetof(Fighter, cpu.csP) - base), NULL);
        put_ptr((u8*) cpu + (offsetof(Fighter, cpu.write_pos) - base), fp->cpu.buffer);
    }
    for (i = 0; i < 3; i++) {
        /* the third has its own list, numbered from FtColAnim_SpycloakStart (ftcolanim.c) */
        restart_overlay(&overlays[i], i < 2 ? Fighter_804D653C : Fighter_804D6538, i < 2 ? FtColAnim_SpycloakStart : 6);
    }
}

int mu_tmce_console_item_kind(const u8* console_item)
{
    return (int) be32(console_item + 0x10);
}

/* The item's disc data and logic by its kind, as Item_80267978, without its assertion. */
static int item_data(Item* ip)
{
    int kind = ip->kind;
    if (kind < 0 || kind > It_Kind_Kyasarin_Egg) {
        return 0;
    }
    if (kind < It_Kind_Kuriboh) {
        ip->xC4_article_data = it_804D6D24 != NULL ? DP(it_804D6D24[kind]) : NULL;
        ip->xB8_itemLogicTable = &it_803F14C4[kind];
    } else if (kind < It_PKind_Start) {
        ip->xC4_article_data = it_804D6D38 != NULL ? DP(it_804D6D38[kind - It_Kind_Kuriboh]) : NULL;
        ip->xB8_itemLogicTable = &it_803F3100[kind - It_Kind_Kuriboh];
    } else if (kind < It_Kind_Old_Kuri) {
        ip->xC4_article_data = it_804D6D30 != NULL ? DP(it_804D6D30[kind - It_PKind_Start]) : NULL;
        ip->xB8_itemLogicTable = &it_803F23CC[kind - It_PKind_Start];
    } else {
        ip->xC4_article_data = it_804A0F60[kind - It_Kind_Old_Kuri];
        ip->xB8_itemLogicTable = &it_803F4D20[kind - It_Kind_Old_Kuri];
    }
    ip->xBC_itemStateContainer = ip->xB8_itemLogicTable->states;
    return ip->xC4_article_data != NULL && ip->xBC_itemStateContainer != NULL &&
           DP(ip->xC4_article_data->x10_modelDesc) != NULL;
}

/* The item's scripts are in the same disc file as its article, so a position in one is as far from it here. */
static void* beside_article(const Item* ip, const u8* console_item, u32 word)
{
    s32 away = (s32) (word - be32(console_item + 0xC4));
    if (!is_heap(word) || (away & 3) != 0 || away > 0x100000 || away < -0x100000) {
        return NULL;
    }
    return (u8*) ip->xC4_article_data + away;
}

int mu_tmce_console_item_fix(void* item, const u8* console_item)
{
    Item* ip = item;
    int i;

    if (!item_data(ip)) {
        return 0;
    }
    ip->xC8_joint = DP(DP(ip->xC4_article_data->x10_modelDesc)->x0_joint);
    ip->xCC_item_attr = DP(ip->xC4_article_data->x0_common_attr);
    ip->xD0_itemStateDesc = NULL;
    if (ip->anim_id >= 0 && ip->anim_id < 0x40 && DP(ip->xC4_article_data->xC_itemStates) != NULL &&
        be32(console_item + 0xD0) != 0)
    {
        ip->xD0_itemStateDesc = &DP(ip->xC4_article_data->xC_itemStates)->x0_itemStateDesc[ip->anim_id];
    }
    ip->x524_cmd.u = beside_article(ip, console_item, be32(console_item + 0x52C));
    for (i = 0; i < 3; i++) {
        /* return addresses and, in the same words, a loop's count */
        u32 word = be32(console_item + 0x534 + i * 4);
        ip->x524_cmd.event_return[i] = is_heap(word) ? beside_article(ip, console_item, word) : (void*) (uintptr_t) word;
    }
    restart_overlay(&ip->x548_colorOverlay, it_804D6D04, FtColAnim_SpycloakStart);

    /* What the game makes for a live item and a savestate does not: its camera box, its joints and swinging parts
     * (mu_tmce_console_item_spawned, it/item.c, makes those again), queued effects. */
    ip->x520_cameraBox = NULL;
    ip->x374_dynamicBonesNum = 0;
    if (ip->xB68 > ARRAY_SIZE(ip->xB6C_vars)) {
        ip->xB68 = 0;
    }
    ip->xBBC_dynamicBoneTable = NULL;
    ip->xBC0 = NULL;
    memset(ip->xD4_dynamicBones, 0, sizeof(ip->xD4_dynamicBones));
    return 1;
}

/* An item a savestate load just made again: its data is a copy, the bone table in it the deleted item's. */
void mu_tmce_item_new_bones(void* gobj)
{
    ((Item*) ((HSD_GObj*) gobj)->user_data)->xBBC_dynamicBoneTable = NULL;
}
