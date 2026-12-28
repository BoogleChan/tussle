/* The players' own skins (slippi-crt-recomp, docs/cosmetics-2026-12-22.md): the way from the game's loading (ft/ftdata.c,
 * gr/grdatfiles.c) to the host's MuHostApi::cosmetics (version 62), which writes a skin's colours over the file's own
 * bytes before anything of it is drawn. Colours only: nothing the match reads changes.
 *
 * (The calls to the host: shim/mu_cosmetics_host.c.) Since version 63 also the costumes players add to a fighter, each with a file of its own, and the stock icons and
 * portraits that go with a skin. Everything of that is made while a match loads or on the character select.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <Runtime/platform.h>
#include <string.h>
#include <dolphin/os.h>

#include <melee/ef/types.h>
#include <melee/ft/types.h>
#include <melee/gm/gm_unsplit.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/initialize.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/tobj.h>

#include <mu_native.h>
#include <mu_work.h>

/* shim/mu_cosmetics_host.c: the host's side, apart because its headers and the decomp's each define ssize_t. */
int mu_cosmetics_host_slots(int port, int ckind);
int mu_cosmetics_host_base(int match, int port, int ckind, const char* file, int added);
int mu_cosmetics_host_file(int port, const char* file, int added, void* to, unsigned int room);
int mu_cosmetics_host_effect(int port, const char* costume_file, int costume, int added, void* to, unsigned int room);
int mu_cosmetics_host_picture(int picture, int match, int port, int ckind, int costume, int added, void* to, unsigned int room,
                              unsigned long long* key);

#define FILE_SPARE (1024 * 1024)          /* what a costume's file has to leave of the match's memory */
#define FILES 12                         /* six players, and the second of two in one */
#define TABLES 96                        /* a match's icons: six players, seven each; twice, as scenes follow each other */
#define TABLE_LENGTH 160                 /* the longest list of pictures, IfAll's, has 130 */

/* All of it is written while a match loads and stays as it is during one, so a rollback leaves it alone. */
static struct {
    _Alignas(32) u8 stock[6][2][2][24 * 24 * 2];
    _Alignas(32) u8 portrait[6][2][136 * 188 * 2];
}* mem_at;   /* outside the library: mu_work.h */
#define mem (*mem_at)
static struct {
    int files, match;
    struct { int port, kind, added; HSD_Archive archive; } f[FILES];
    /* A player's own copy of the effect file its fighter shares with others (Fox's and Falco's Reflector), with its skin's
     * colours: which of the game's effect files it stands for, and its models. A port's two fighters (Popo and Nana, Zelda
     * and Sheik) each have theirs. */
    struct { int bank; struct EF_EffectDesc* descs; HSD_Archive archive; } fx[6][2];
} own;
typedef struct Shown {
    unsigned long long key;
    int turn;                            /* which of the two copies is on screen: the next goes to the other */
    struct HSD_ImageDesc desc[2];
} Shown;
typedef DISC_PTR(struct HSD_ImageDesc) ImageSlot;
static struct {
    Shown shown[6][3];                   /* a port's icon, its other form's (Zelda and Sheik), its portrait */
    struct { ImageSlot* disc; int port, picture; u32 used; ImageSlot slot[TABLE_LENGTH]; } t[TABLES];
    u32 clock;
} pics;

MU_WORK(cosmetics, mem_at)
MU_EXCLUSIONS(cosmetics, MU_EXCLUDE(mem_at), MU_EXCLUDE(own), MU_EXCLUDE(pics))

int mu_cosmetics_base(int match, int port, int ckind, int costume)
{
    const int count = gm_GetNumCostumesForCKind((u8) ckind);
    if (costume < count || count == 0) return costume;
    return mu_cosmetics_host_base(match, port, ckind, NULL, costume - count + 1);
}

int mu_cosmetics_icon_base(int port, int ckind, int costume)
{
    /* The host answers for a match once: this is asked each frame, by each icon. */
    static struct { int match, ckind, costume, base; } last[6][2];
    const int second = ckind == CKind_Seak;
    if (port < 0 || port >= 6) return 0;
    if (last[port][second].match != own.match || last[port][second].ckind != ckind || last[port][second].costume != costume) {
        const int base = mu_cosmetics_base(1, port, ckind, costume);
        last[port][second].match = own.match;
        last[port][second].ckind = ckind;
        last[port][second].costume = costume;
        last[port][second].base = base < 0 ? 0 : base;
    }
    return last[port][second].base;
}

int mu_cosmetics_base_of(int port, const char* file, int added)
{
    return mu_cosmetics_host_base(1, port, -1, file, added);
}

int mu_cosmetics_next(int port, int ckind, int costume, int step)
{
    const int count = gm_GetNumCostumesForCKind((u8) ckind);
    const u32 has = (u32) mu_cosmetics_host_slots(port, ckind);
    int all = count, i;
    for (i = 0; i < 32; i++) if (has >> i & 1) all = count + i + 1;
    if (count == 0) return 0;
    if (costume >= all) costume = step > 0 ? all - 1 : 0;
    do {
        costume = (costume + step + all) % all;
    } while (costume >= count && !(has >> (costume - count) & 1));
    return costume;
}

void mu_cosmetics_files_clear(void)
{
    memset(own.fx, 0, sizeof own.fx);
    own.files = 0;
    own.match++;
}

HSD_Archive* mu_cosmetics_file(int port, int kind, const char* file, int added)
{
    u8* to;
    int i, size;
    for (i = 0; i < own.files; i++)
        if (own.f[i].port == port && own.f[i].kind == kind && own.f[i].added == added) return &own.f[i].archive;
    if (own.files == FILES) return NULL;
    /* From the scene's own memory, as the disc's files are: gone with it. */
    size = mu_cosmetics_host_file(port, file, added, NULL, 0);
    if (size <= 0) return NULL;
    if (OSCheckHeap(HSD_GetHeap()) < size + FILE_SPARE) {
        OSReport("cosmetics: no memory for %s's added costume (%d KB)\n", file, size / 1024);
        return NULL;
    }
    to = HSD_MemAlloc(OSRoundUp32B(size));
    if (to == NULL) return NULL;
    size = mu_cosmetics_host_file(port, file, added, to, (unsigned int) size);
    if (size <= 0 || HSD_ArchiveParse(&own.f[own.files].archive, to, (size_t) size) != 0) return NULL;
    own.f[own.files].port = port;
    own.f[own.files].kind = kind;
    own.f[own.files].added = added;
    return &own.f[own.files++].archive;
}

/* ---- a stage whose skin is made on a downloaded file (SSBM Nucleus): the host has one file to load in the disc's
 * place, the disc's stage with another look on the parts that can take it (file_check.h's stage). From the scene's
 * own memory, as an added costume's file. NULL: the disc's own is loaded, as ever (no such skin, or no room for it). */
int mu_cosmetics_host_stage(const char* file, void* to, unsigned int room);
HSD_Archive* mu_cosmetics_stage_file(const char* file)
{
    static HSD_Archive archive;
    u8* to;
    int size = mu_cosmetics_host_stage(file, NULL, 0);
    if (size <= 0) return NULL;
    if (OSCheckHeap(HSD_GetHeap()) < size + FILE_SPARE) {
        OSReport("cosmetics: no memory for %s's skin (%d KB)\n", file, size / 1024);
        mu_cosmetics_host_stage(file, &archive, 0); /* (hands the host's copy back) */
        return NULL;
    }
    to = HSD_MemAlloc(OSRoundUp32B(size));
    if (to == NULL) { mu_cosmetics_host_stage(file, &archive, 0); return NULL; }
    size = mu_cosmetics_host_stage(file, to, (unsigned int) size);
    if (size <= 0 || HSD_ArchiveParse(&archive, to, (size_t) size) != 0) return NULL;
    return &archive;
}

extern EF_DAT_Entry efAsync_DatEntries[EF_DAT_FILE_MAX + 1];

/* ---- effects. A fighter is being made (mu_ftData_cosmetics): if its player's skin colours the effect file the fighter
 * shares, the player gets a copy of that file, from the scene's own memory as an added costume's is. Made while the match
 * loads; efLib_Create then takes a model of this fighter's from the copy instead of the game's own file. Colours only: the
 * copy has the same models, so nothing a match reads differs. */
void mu_cosmetics_effects(int port, int second, const char* costume_file, int costume, int added, int bank)
{
    u8* to;
    int size;
    u8* table;                           /* eff<X>DataTable: two banks of particles, then the models */
    if (port < 0 || port >= 6 || costume_file == NULL) return;
    second = second != 0;
    own.fx[port][second].descs = NULL;
    if (bank < 0 || bank >= EF_DAT_FILE_MAX || efAsync_DatEntries[bank].ef_DAT_file == NULL) return;
    size = mu_cosmetics_host_effect(port, costume_file, costume, added, NULL, 0);
    if (size <= 0) return;
    if (OSCheckHeap(HSD_GetHeap()) < size + FILE_SPARE) {
        OSReport("cosmetics: no memory for %s with a skin's colours (%d KB)\n", efAsync_DatEntries[bank].ef_DAT_file, size / 1024);
        return;
    }
    to = HSD_MemAlloc(OSRoundUp32B(size));
    if (to == NULL) return;
    size = mu_cosmetics_host_effect(port, costume_file, costume, added, to, (unsigned int) size);
    if (size <= 0 || HSD_ArchiveParse(&own.fx[port][second].archive, to, (size_t) size) != 0) return;
    table = HSD_ArchiveGetPublicAddress(&own.fx[port][second].archive, efAsync_DatEntries[bank].effDataTable_name);
    if (table == NULL) return;
    own.fx[port][second].bank = bank;
    own.fx[port][second].descs = (struct EF_EffectDesc*) (table + 8);
}

/* efLib_Create: the model `gfx_id` names, for an effect of `owner`'s. The game's own unless the owner is a fighter whose
 * player has a copy of that effect file. */
void* mu_cosmetics_effect(int gfx_id, HSD_GObj* owner, void* desc)
{
    Fighter* fp;
    int second;
    if (owner == NULL || owner->classifier != HSD_GOBJ_CLASS_FIGHTER || owner->user_data == NULL) return desc;
    fp = owner->user_data;
    if (fp->player_idx >= 6) return desc;
    second = fp->kind == Ft_Kind_Nana || fp->kind == Ft_Kind_Seak;
    if (own.fx[fp->player_idx][second].descs == NULL || own.fx[fp->player_idx][second].bank != gfx_id / 1000) return desc;
    return &own.fx[fp->player_idx][second].descs[gfx_id % 1000];
}

/* ---- pictures. A TObj's animation takes its picture from a list in the disc's file; where a skin has one of its own the
 * TObj gets a copy of the list with that one put in. The draw code uses a palette for indexed pictures only, so a picture
 * of direct colours needs nothing else. */

/* The port's picture for one form of its fighter, or NULL. */
static struct HSD_ImageDesc* shown(int picture, int form, int match, int port, int ckind, int costume)
{
    Shown* s = &pics.shown[port][picture ? 2 : form];
    const int count = gm_GetNumCostumesForCKind((u8) ckind), next = s->turn ^ 1, base = mu_cosmetics_base(match, port, ckind, costume);
    u8* to = picture ? mem.portrait[port][next] : mem.stock[port][form][next];
    struct HSD_ImageDesc* d = &s->desc[next];
    int got;
    if (base < 0) return NULL;
    got = mu_cosmetics_host_picture(picture, match, port, ckind, base, costume >= count ? costume - count + 1 : 0, to,
                                    picture ? sizeof mem.portrait[0][0] : sizeof mem.stock[0][0][0], &s->key);
    if (got == 0) return NULL;
    if (got == 1) return &s->desc[s->turn];
    s->turn = next;
    memset(d, 0, sizeof *d);
    d->image_ptr.raw = (mu_u32) (mu_uptr) to;
    d->width = picture ? 136 : 24;
    d->height = picture ? 188 : 24;
    d->format = GX_TF_RGB5A3;
    return d;
}

HSD_TObj* mu_cosmetics_tobj(HSD_JObj* jobj)
{
    HSD_DObj* d;
    if (jobj == NULL || (jobj->flags & (JOBJ_PTCL | JOBJ_SPLINE))) return NULL;
    for (d = jobj->u.dobj; d != NULL; d = d->next)
        if (d->mobj != NULL && d->mobj->tobj != NULL && d->mobj->tobj->imagetbl != NULL) return d->mobj->tobj;
    return NULL;
}

/* The list the TObj goes by: the disc's, whether it has a copy or not. */
static ImageSlot* disc_list(const HSD_TObj* tobj, int* table)
{
    ImageSlot* list = (ImageSlot*) tobj->imagetbl;
    int i;
    *table = -1;
    for (i = 0; i < TABLES; i++)
        if (pics.t[i].disc != NULL && list == pics.t[i].slot) {
            *table = i;
            return pics.t[i].disc;
        }
    return list;
}

/* Which of the list its animation chose, -1 none. */
static int place(const HSD_TObj* tobj, const ImageSlot* disc, int table)
{
    int i;
    for (i = 0; i < TABLE_LENGTH; i++)
        if (DP(disc[i]) == tobj->imagedesc || (table >= 0 && DP(pics.t[table].slot[i]) == tobj->imagedesc)) return i;
    return -1;
}

static void put(HSD_TObj* tobj, int picture, int port, ImageSlot* disc, int table, int forms, const int* at, struct HSD_ImageDesc* const* mine)
{
    int i, now = at[forms - 1], any = 0;
    for (i = 0; i < forms; i++) any |= mine[i] != NULL;
    tobj->imagedesc = DP(disc[now]);
    tobj->imagetbl = (void*) disc;
    if (!any) return;
    if (table < 0 || pics.t[table].port != port || pics.t[table].picture != picture) {
        table = 0;
        for (i = 0; i < TABLES; i++) {
            if (pics.t[i].disc == disc && pics.t[i].port == port && pics.t[i].picture == picture) {
                table = i;
                break;
            }
            if (pics.t[i].used < pics.t[table].used) table = i;
        }
        pics.t[table].disc = disc;
        pics.t[table].port = port;
        pics.t[table].picture = picture;
    }
    pics.t[table].used = ++pics.clock;
    memcpy(pics.t[table].slot, disc, sizeof pics.t[table].slot);
    for (i = 0; i < forms; i++)
        if (mine[i] != NULL && DP(disc[at[i]])->width == mine[i]->width && DP(disc[at[i]])->height == mine[i]->height)
            pics.t[table].slot[at[i]].raw = (mu_u32) (mu_uptr) mine[i];
    tobj->imagetbl = (void*) pics.t[table].slot;
    tobj->imagedesc = DP(pics.t[table].slot[now]);
}

void mu_cosmetics_picture(HSD_TObj* tobj, int picture, int match, int port, int ckind, int costume)
{
    struct HSD_ImageDesc* mine;
    ImageSlot* disc;
    int table, at;
    if (tobj == NULL || tobj->imagetbl == NULL || tobj->imagedesc == NULL || port < 0 || port >= 6) return;
    disc = disc_list(tobj, &table);
    if ((at = place(tobj, disc, table)) < 0) return;
    mine = shown(picture, 0, match, port, ckind, costume);
    put(tobj, picture, port, disc, table, 1, &at, &mine);
}

struct HSD_ImageDesc* mu_cosmetics_door_icon(int port, int ckind, int costume)
{
    return port >= 0 && port < 6 ? shown(0, ckind == CKind_Seak, 0, port, ckind, costume) : NULL;
}

void mu_cosmetics_icon(HSD_TObj* tobj, int port, int ckind, int costume, int form)
{
    /* Zelda and Sheik change into each other in a match, and their icon with them: both are put in the list now. */
    struct HSD_ImageDesc* mine[2];
    ImageSlot* disc;
    int table, i, at[2], base[2], kind[2];
    if (ckind != CKind_Zelda && ckind != CKind_Seak) {
        mu_cosmetics_picture(tobj, 0, 1, port, ckind, costume);
        return;
    }
    if (tobj == NULL || tobj->imagetbl == NULL || tobj->imagedesc == NULL || port < 0 || port >= 6) return;
    kind[0] = form == Ft_Kind_Seak ? CKind_Zelda : CKind_Seak;
    kind[1] = form == Ft_Kind_Seak ? CKind_Seak : CKind_Zelda;
    disc = disc_list(tobj, &table);
    for (i = 0; i < 2; i++) {
        base[i] = mu_cosmetics_base(1, port, kind[i], costume);
        HSD_TObjReqAnim(tobj, gm_80168B34(kind[i], kind[i] == CKind_Seak ? Ft_Kind_Seak : Ft_Kind_Zelda, base[i] < 0 ? 0 : base[i]));
        HSD_TObjAnim(tobj);
        at[i] = place(tobj, disc, table);
        if (at[i] < 0) return;
        mine[i] = shown(0, i, 1, port, kind[i], costume);
    }
    put(tobj, 0, port, disc, table, 2, at, mine);
}
