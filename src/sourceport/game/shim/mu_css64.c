/* The character select's Smash 64 style (Data > Cosmetics > Character select; docs/css-64-mockup-2026-12-27.md): the
 * fighter itself stands in the door in the portrait's place. While its coin is held it turns in its idle, a white light
 * flickering at its feet; chosen, it faces the front and plays a pose of the results screen, whose last frame stays.
 *
 * - The numbers are Smash 64's (mnPlayersVSFighterProcUpdate, mnPlayersVSSpotlightProcUpdate): 2 degrees a frame, 20 to
 *   the front, the light there on every other frame. Its turning goes on when another fighter comes under the coin.
 * - Drawn by the portrait's own mesh (door_disp), so it is behind and in front of whatever the portrait is; the portrait
 *   stays while a fighter's files are on their way, and where they can't be had.
 * - The host reads the files on a thread of its own (MU_COSM_MODEL), with the player's skin already in them.
 * - Only a picture on this screen: the game's random numbers are left alone and nothing is sent.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftdata.h>
#include <melee/ft/types.h>
#include <melee/gm/gm_1601.h>
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <melee/lb/lb_00F9.h>
#include <melee/lb/lbanim.h>
#include <melee/lb/lbfile.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/lb/lbvector.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/initialize.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/state.h>
#include <mu_css64.h>
#include "mu_posed_fx.h"

extern struct StringPair { char* a; char* b; } ftData_803C1F40[Ft_Kind_Max];   /* a fighter's own data: file, symbol */
extern Fighter_CostumeStrings* ftData_803C2360[Ft_Kind_Max];                    /* its costumes' files */
extern const char* mu_test_getenv(const char* name);
char* gm_80160438(s32 ckind);
void mu_audio_fighters(u64 want, int quiet);
int mu_audio_fighter_sound(int id, int vol, int pan);
u64 lbAudioAx_80026E84(CharacterKind ckind);
int lbAudioAx_800236B8(int voice);
int mu_css_style(void);
int mu_css_try_asked(void);
int mu_cosmetics_host_model(int port, const char* costume_file, int kind, int costume, int added, int own, void* to, unsigned int room);

#define DOORS 4
#define LIGHTS 8
#define KINDS 27
#define SPARE (512 * 1024)     /* what a model leaves of the select's memory */
#define PORTRAIT_AFTER 20      /* frames a door waits empty for its fighter before the portrait stands in */

/* The height each fighter is seen at, in its own units, idle. The camera stands still there whatever the
 * fighter does, as Smash 64's: a pose may reach out of the frame. Measured from the models (tools/melee_mockup/examples/
 * css-64, MOCKUP.measure). */
static const f32 seen[KINDS] = {
    21.67f,   /* Mario */
    25.65f,   /* Fox */
    29.85f,   /* CaptainFalcon */
    31.0f,   /* DonkeyKong */
    18.07f,   /* Kirby */
    49.12f,   /* Bowser */
    23.67f,   /* Link */
    22.0f,   /* Sheik */
    21.06f,   /* Ness */
    26.4f,   /* Peach */
    26.4f,   /* Popo */
    26.4f,   /* Nana */
    21.96f,   /* Pikachu */
    32.08f,   /* Samus */
    25.07f,   /* Yoshi */
    18.01f,   /* Jigglypuff */
    32.57f,   /* Mewtwo */
    20.88f,   /* Luigi */
    26.39f,   /* Marth */
    24.11f,   /* Zelda */
    25.1f,   /* YoungLink */
    21.14f,   /* DrMario */
    28.25f,   /* Falco */
    43.04f,   /* Pichu */
    25.5f,   /* GameAndWatch */
    32.58f,   /* Ganondorf */
    27.93f,   /* Roy */
};

/* Which poses are played, a bit for each (1 to 3 the victories, 4 Selected): the ones the fighter stays in its place in.
 * Left out are those in which its middle goes further than 0.17 of the frame's height to a side or 0.14 up, or a quarter
 * of it is out of the frame (each frame of each pose measured in the game). Kirby's dances all go across the door: he
 * has Selected alone. Donkey Kong's third, 0.15 up, is the least of his. */
static const u8 steady[KINDS] = {
    1 << 1 | 1 << 2,   /* Mario */
    0x1E,   /* Fox */
    1 << 2 | 1 << 3,   /* CaptainFalcon */
    1 << 3,   /* DonkeyKong */
    1 << 4,   /* Kirby */
    1 << 1 | 1 << 3,   /* Bowser */
    0x1E,   /* Link */
    0x1E,   /* Sheik */
    1 << 1 | 1 << 3 | 1 << 4,   /* Ness */
    0x1E,   /* Peach */
    1 << 2 | 1 << 3,   /* Popo */
    1 << 2 | 1 << 3,   /* Nana */
    1 << 2 | 1 << 3,   /* Pikachu */
    0x1E,   /* Samus */
    0x1E,   /* Yoshi */
    1 << 3,   /* Jigglypuff */
    1 << 1 | 1 << 2 | 1 << 4,   /* Mewtwo */
    1 << 2 | 1 << 4,   /* Luigi */
    0x1E,   /* Marth */
    0x1E,   /* Zelda */
    0x1E,   /* YoungLink */
    1 << 1 | 1 << 2,   /* DrMario */
    1 << 1 | 1 << 3 | 1 << 4,   /* Falco */
    1 << 1 | 1 << 4,   /* Pichu */
    1 << 1 | 1 << 2,   /* GameAndWatch */
    1 << 1 | 1 << 2 | 1 << 4,   /* Ganondorf */
    0x1E,   /* Roy */
};

typedef struct Body {
    PosedModel model;
    PosedFx* fx;                    /* its poses' effects */
    void *own, *look;               /* its two files */
    HSD_Archive own_archive, look_archive;
} Body;
typedef struct Look { int ckind, costume, added, skins; } Look;
enum { TURNS = 0, TO_FRONT = 1, POSES = 2 };
typedef struct Door {
    HSD_DObj* dobj;
    HSD_JObj* jobj;
    Look want, have;                /* have.ckind -1: no model */
    Body body[2];                   /* the second: Nana */
    int failed;                     /* what is wanted can't be had */
    int waited, tint, held;
    u8 how, pose;
    f32 angle, idle, frame, blend;
    f32 back;                       /* the idle's frame the pose began from */
    f32 clock;                      /* the pose's script, which goes on after its last frame */
    int voice[4];                   /* the pose's sounds, to stop when it is left */
    u8 voices;
} Door;

static struct {
    int on, doors;
    HSD_CObj *select, *eye;
    HSD_LObj *select_lights, *lights;
    HSD_Fog* fog;
    GXColor color[LIGHTS];          /* the lights', undimmed */
    void* common;                   /* PlCo.dat */
    HSD_Archive common_archive;
    Door door[DOORS];
    u32 ticks, dice;
    int skins;
    u32 loud;                       /* a sound of the select plays until then */
} css;
static _Alignas(32) u8 light[64 * 32];   /* I8 */

static int trying;   /* the style tried out, + 1 */

MU_EXCLUSIONS(css64, MU_EXCLUDE(css), MU_EXCLUDE(light), MU_EXCLUDE(trying))

/* ---- files ---- */
static int option(void)   /* bit 0 the style; 1 to 3 the pose: 0 any of the three, 1 to 3 that one, 4 Selected */
{
    const char* v = mu_test_getenv("MELEE_TEST_CSS64");   /* tests: "1" to "5", the pose + 1 */
    if (v != NULL && *v >= '1' && *v <= '5') {
        return 1 | (*v - '1') << 1;
    }
    return trying != 0 ? (mu_css_style() & ~1) | (trying == 2) : mu_css_style();
}

int mu_css_try_begin(void)
{
    const int asked = mu_css_try_asked();
    if (asked != 0) {
        trying = asked;
    }
    return asked != 0;
}

int mu_css_trying(void)
{
    return trying != 0;
}

int mu_css_try_over(void)
{
    const int was = trying;
    trying = 0;
    return was != 0;
}

int mu_css64_on(void)
{
    return css.on;
}

/* A whole file of the disc, `to` NULL: its size. */
static int disc_file(const char* name, void* to, int size)
{
    if (to == NULL) {
        return DVDConvertPathToEntrynum(lbFileGetFullName(name)) == -1 ? 0 : (int) lbFileGetSize(name);
    }
    return lbFile_ReadRange(name, 0, to, size) ? size : 0;
}

/* One of a fighter's two files: its size, 0 none, -1 on its way. */
static int file_get(int door, int kind, const Look* k, int own, void* to, int room)
{
    const char* costume = ftData_803C2360[kind][k->costume].dat_filename;
    int got;
    if (costume == NULL) {
        costume = ftData_803C2360[kind][0].dat_filename;   /* Mr. Game & Watch's costumes are colours alone */
    }
    got = mu_cosmetics_host_model(door, costume, kind, k->costume, k->added, own, to, (unsigned int) room);
    return got != 0 ? got : k->added != 0 && !own ? 0 : disc_file(own ? ftData_803C1F40[kind].a : costume, to, room);
}

static void* file_take(int door, int kind, const Look* k, int own, int size, HSD_Archive* archive)
{
    void* at = HSD_MemAlloc(OSRoundUp32B(size));
    if (at == NULL) {
        return NULL;
    }
    if (file_get(door, kind, k, own, at, size) != size || HSD_ArchiveParse(archive, at, size) == -1) {
        HSD_Free(at);
        return NULL;
    }
    return at;
}

/* Where a symbol of a file is in its data (Nana's animations are in Popo's file, at a symbol of their own). */
static u32 symbol_at(const char* file, const char* name)
{
    _Alignas(32) u8 head[32], tail[96];
    HSD_ArchiveHeader* h = (HSD_ArchiveHeader*) head;
    u32 at, from, i, n;
    if (!lbFile_ReadRange(file, 0, head, 32)) {
        return 0;
    }
    n = h->nb_public;
    from = 0x20 + h->data_size + 4 * h->nb_reloc;
    at = from & ~31u;
    if (n > 4 || !lbFile_ReadRange(file, at, tail, h->file_size - at < 96 ? h->file_size - at : 96)) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        const u8* e = tail + (from - at) + 8 * i;
        const u32 value = (u32) e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3], word = (u32) e[4] << 24 | e[5] << 16 | e[6] << 8 | e[7];
        const u32 text = from - at + 8 * n + word;
        if (text < sizeof tail && strncmp((const char*) tail + text, name, sizeof tail - text) == 0) {
            return value;
        }
    }
    return 0;
}

/* The parts a fighter starts with (its Init's; the launcher's FighterModel::default_parts). */
static void parts_start(int kind, int costume, s8* part)
{
    int i;
    for (i = 0; i < POSED_PARTS; i++) {
        part[i] = -1;
    }
    part[0] = 0;
    switch (kind) {
    case Ft_Kind_Kirby: case Ft_Kind_Popo: case Ft_Kind_Nana: case Ft_Kind_Pikachu: case Ft_Kind_Mars: case Ft_Kind_Zelda: case Ft_Kind_Emblem:
        part[1] = 0;
        break;
    case Ft_Kind_Link: case Ft_Kind_CLink:
        part[1] = part[2] = 0;
        break;
    case Ft_Kind_Peach:   /* the second costume's crown is another */
        part[2] = part[4] = 0;
        part[costume == 1 ? 5 : 1] = 0;
        if (costume != 1) {
            part[6] = 0;
        }
        break;
    case Ft_Kind_Pichu:
        if (costume >= 1 && costume <= 3) {
            part[costume] = 0;
        }
        break;
    case Ft_Kind_GameWatch:
        part[2] = part[3] = 0;
        break;
    default:
        break;
    }
}

static void body_free(Body* b)
{
    mu_posed_fx_free(b->fx);
    if (b->own != NULL || b->look != NULL) {
        mu_posed_free(&b->model);
    }
    if (b->own != NULL) {
        HSD_Free(b->own);
    }
    if (b->look != NULL) {
        HSD_Free(b->look);
    }
    memset(b, 0, sizeof *b);
    b->model.kind = -1;
}

static int body_load(Body* b, int door, int kind, const Look* k, const Body* popo, int own_size, int look_size)
{
    const Fighter_CostumeStrings* files = &ftData_803C2360[kind][k->costume];
    const char* joint = files->joint_name != NULL ? files->joint_name : ftData_803C2360[kind][0].joint_name;
    static char actions[16];
    PosedSource src;
    memset(b, 0, sizeof *b);
    b->model.kind = -1;
    b->own = file_take(door, kind, k, 1, own_size, &b->own_archive);
    b->look = b->own != NULL ? file_take(door, kind, k, 0, look_size, &b->look_archive) : NULL;
    if (b->look == NULL) {
        body_free(b);
        return 0;
    }
    memset(&src, 0, sizeof src);
    src.kind = kind;
    src.costume = k->costume;
    src.data = HSD_ArchiveGetPublicAddress(&b->own_archive, ftData_803C1F40[kind].b);
    src.joint = HSD_ArchiveGetPublicAddress(&b->look_archive, joint);
    src.archive = &b->look_archive;
    if (src.data == NULL || src.joint == NULL) {
        body_free(b);
        return 0;
    }
    parts_start(kind, k->costume, src.part);
    src.poses = 1 << POSED_WIN1 | 1 << POSED_WIN2 | 1 << POSED_WIN3 | 1 << POSED_SELECTED | 1 << POSED_WAIT;
    src.results = gm_80160438(k->ckind);
    if (kind == Ft_Kind_Nana) {
        src.results_at = symbol_at(src.results, "ftDemoResultMotionFileNana");
        src.idle = popo->model.data;
    }
    strncpy(actions, ftData_803C1F40[kind == Ft_Kind_Nana ? Ft_Kind_Popo : kind].a, 4);   /* PlMr.dat: PlMrAJ.dat */
    strcpy(actions + 4, "AJ.dat");
    src.actions = actions;
    if (files->matanim_joint_name != NULL || ftData_803C2360[kind][0].matanim_joint_name != NULL) {
        src.faces = HSD_ArchiveGetPublicAddress(&b->look_archive, files->matanim_joint_name != NULL ? files->matanim_joint_name
                                                                                                     : ftData_803C2360[kind][0].matanim_joint_name);
    }
    mu_posed_load(&b->model, &src);
    mu_posed_size(&b->model, DP(src.data->x0)->model_scaling);
    b->fx = mu_posed_fx_make(&b->model, door);
    return b->model.tree[POSED_WAIT] != NULL;
}

static void door_free(Door* d)
{
    body_free(&d->body[0]);
    body_free(&d->body[1]);
    d->have.ckind = -1;
}

/* What the door wants, once its files are there. */
static void door_load(int door)
{
    Door* d = &css.door[door];
    const int kind[2] = { Player_800325C8(d->want.ckind, 0), Ft_Kind_Nana };
    const int bodies = d->want.ckind == CKind_PopoNana ? 2 : 1;
    int size[2][2], total = 0, coming = 0, i, k;
    Body made[2];
    if (kind[0] < 0 || kind[0] >= KINDS || seen[kind[0]] == 0.0f) {
        d->failed = 1;
        return;
    }
    for (i = 0; i < bodies; i++) {   /* all are asked for at once */
        for (k = 0; k < 2; k++) {
            size[i][k] = file_get(door, kind[i], &d->want, k, NULL, 0);
            coming |= size[i][k] < 0;
            total += size[i][k];
        }
    }
    if (coming) {
        return;
    }
    for (i = 0; i < bodies; i++) {
        if (size[i][0] == 0 || size[i][1] == 0) {
            d->failed = 1;
            return;
        }
    }
    if (d->have.ckind != d->want.ckind) {
        door_free(d);
    }
    if (OSCheckHeap(HSD_GetHeap()) < total * 2 + SPARE) {   /* the model made of it is smaller than its file */
        door_free(d);
        if (OSCheckHeap(HSD_GetHeap()) < total * 2 + SPARE) {
            OSReport("select: no memory for fighter %d's model (%d KB)\n", kind[0], total / 1024);
            d->failed = 1;
            return;
        }
    }
    memset(made, 0, sizeof made);
    for (i = 0; i < bodies; i++) {
        if (!body_load(&made[i], door, kind[i], &d->want, &made[0], size[i][1], size[i][0])) {
            body_free(&made[i]);
            if (i == 1) {
                body_free(&made[0]);
            }
            d->failed = 1;
            return;
        }
    }
    door_free(d);
    for (i = 0; i < bodies; i++) {
        d->body[i] = made[i];
    }
    d->have = d->want;
    d->waited = 0;
}

/* ---- each frame ---- */
static u32 roll(void)   /* the game's own random numbers are the match's: not touched */
{
    css.dice = css.dice * 1103515245u + 12345u + css.ticks;
    return css.dice >> 16;
}

static f32 frames_of(const Door* d, int pose)
{
    const FigaTree* t = d->body[0].model.tree[pose];
    return t != NULL && t->frames > 1.0f ? t->frames : 1.0f;
}

static void voices_stop(Door* d)
{
    int i;
    for (i = 0; i < 4 && i < d->voices; i++) {
        if (d->voice[i] != -1) {
            lbAudioAx_800236B8(d->voice[i]);
        }
    }
    d->voices = 0;
}

static void pose_left(Door* d)   /* its sounds stop and its effects go */
{
    voices_stop(d);
    mu_posed_fx_clear(d->body[0].fx);
    mu_posed_fx_clear(d->body[1].fx);
}

void mu_css64_door(int door, int ckind, int costume, int added, int held)
{
    Door* d = &css.door[door];
    if (!css.on || door >= css.doors || d->dobj == NULL) {
        return;
    }
    if (css.ticks % 16 == 0) {
        css.skins = mu_cosmetics_host_model(0, NULL, 0, 0, 0, 0, NULL, 0);   /* a skin changed: the same fighter again */
    }
    if (d->want.skins != css.skins) {
        d->want.skins = css.skins;
        d->failed = 0;
    }
    if (ckind != d->want.ckind || costume != d->want.costume || added != d->want.added) {
        if (d->want.ckind < 0) {   /* the door was empty */
            d->how = held ? TURNS : TO_FRONT;
            d->angle = d->idle = 0.0f;
        }
        if (ckind != d->want.ckind) {
            voices_stop(d);
        }
        d->want.ckind = ckind;
        d->want.costume = costume;
        d->want.added = added;
        d->failed = d->waited = 0;
    }
    if (ckind < 0) {
        if (d->have.ckind >= 0) {
            voices_stop(d);
            door_free(d);
        }
        return;
    }
    d->held = held;
    if (d->waited < PORTRAIT_AFTER) {
        d->waited++;
    }
}

/* The pose's own sounds and effects, as the results screen has them: where its script says. */
static void pose_script(Door* d)
{
    int i, n;
    for (i = 0; i < 2 && d->body[i].model.root != NULL; i++) {
        PosedScript s;
        mu_posed_script(&d->body[i].model, d->pose, d->clock, &s);
        for (n = 0; n < s.sounds; n++) {
            const u8* any = s.sound[n].any;
            if (any != NULL && s.sound[n].of > 0) {
                any += 4 * (roll() % s.sound[n].of);
                s.sound[n].id = (int) ((u32) any[0] << 24 | any[1] << 16 | any[2] << 8 | any[3]);
            }
            d->voice[d->voices++ & 3] = mu_audio_fighter_sound(s.sound[n].id, s.sound[n].vol, s.sound[n].pan);
            if (d->voices > 200) {
                d->voices -= 100;
            }
            css.loud = css.ticks + 60;
        }
        if (d->body[i].fx != NULL) {   /* made where its joints are on this frame */
            mu_posed_turn(&d->body[i].model, 0.0f, 0.0f);
            mu_posed_set(&d->body[i].model, d->pose, d->frame, &s);
            mu_posed_fx_step(d->body[i].fx, &s);
        }
    }
    d->clock += 1.0f;
}

/* The pose of the setting, if the fighter stays in its place in it; else any victory it does so in, or Selected. */
static int pose_pick(int kind, int want)
{
    int list[3], n = 0, i;
    if (want >= 1 && want <= 4 && (steady[kind] >> want & 1)) {
        return want;
    }
    for (i = 1; i <= 3; i++) {
        if (steady[kind] >> i & 1) {
            list[n++] = i;
        }
    }
    return n != 0 ? list[roll() % n] : POSED_SELECTED;
}

static void door_step(Door* d)
{
    const f32 idle = frames_of(d, POSED_WAIT);
    if (d->have.ckind < 0) {
        return;
    }
    d->idle += 1.0f;
    if (d->idle >= idle) {
        d->idle = fmodf(d->idle, idle);
    }
    if (d->blend < 1.0f) {
        d->blend += 0.125f;
    }
    if (d->held && d->how != TURNS) {
        if (d->how == POSES) {   /* lifted: back to the idle from the pose as it stands */
            d->back = d->frame;
            d->blend = 0.0f;
            pose_left(d);
        }
        d->how = TURNS;
    } else if (!d->held && d->how == TURNS) {
        d->how = TO_FRONT;
        css.loud = css.ticks + 60;   /* the fighter's name is called */
    }
    if (d->how == TURNS) {
        d->angle = fmodf(d->angle + 2.0f, 360.0f);
    } else if (d->how == TO_FRONT) {
        if (d->angle >= 0.1f) {
            d->angle += 20.0f;
        }
        if (d->angle < 0.1f || d->angle > 360.0f) {
            const int want = option() >> 1, kind = d->body[0].model.kind;
            d->angle = 0.0f;
            d->how = POSES;
            d->pose = pose_pick(kind, want);
            if (d->body[0].model.tree[d->pose] == NULL) {
                d->pose = POSED_WIN1;
            }
            d->frame = d->clock = 0.0f;
            d->back = d->idle;
            d->blend = 0.0f;
        }
    } else if (d->frame < frames_of(d, d->pose) - 1.0f) {
        d->frame += 1.0f;
    }
    if (d->how == POSES) {
        pose_script(d);
    }
}

void mu_css64_frame(void)
{
    static int next;
    int i;
    if (!css.on) {
        return;
    }
    css.ticks++;
    for (i = 0; i < css.doors; i++) {   /* one door's model a frame at most */
        Door* d = &css.door[(next + i) % css.doors];
        if (d->dobj != NULL && d->want.ckind >= 0 && !d->failed && memcmp(&d->want, &d->have, sizeof d->want) != 0) {
            door_load((next + i) % css.doors);
            if (memcmp(&d->want, &d->have, sizeof d->want) == 0) {
                next = (next + i + 1) % css.doors;
                break;
            }
        }
    }
    {
        u64 sounds = 0;
        for (i = 0; i < css.doors; i++) {
            if (css.door[i].have.ckind >= 0) {
                sounds |= lbAudioAx_80026E84(css.door[i].have.ckind);
            }
        }
        mu_audio_fighters(sounds, css.ticks > css.loud);
    }
    for (i = 0; i < css.doors; i++) {
        door_step(&css.door[i]);
    }
    mu_posed_fx_run();
}

void mu_css64_tint(int door, int k)
{
    css.door[door].tint = k;
}

/* ---- drawing ---- */
static f32 smooth(f32 u)
{
    return u * u * (3.0f - 2.0f * u);
}

/* A quad across the picture's whole depth: x0 y0 - x1 y1 of its half sizes, `picture` or one colour. */
static void light_draw(f32 half_w, f32 half_h, f32 x, f32 y, f32 w, f32 h)
{
    static const f32 corner[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    GXTexObj tex;
    Mtx one;
    int i;
    PSMTXIdentity(one);
    GXSetCurrentMtx(0);
    GXLoadPosMtxImm(one, 0);
    GXSetNumChans(0);
    GXInitTexObj(&tex, light, 64, 32, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&tex, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&tex, GX_TEXMAP0);
    GXClearVtxDesc();
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ONE);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        GXPosition3f32((x + corner[i][0] * w) * half_w, (y + corner[i][1] * h) * half_h, -990.0f);
        GXTexCoord2f32(corner[i][0] * 0.5f + 0.5f, 0.5f - corner[i][1] * 0.5f);
    }
    GXEnd();
    HSD_StateInvalidate(-1);
}

static void light_make(void)
{
    int x, y;
    for (y = 0; y < 32; y++) {
        for (x = 0; x < 64; x++) {
            const f32 dx = (x + 0.5f) / 32.0f - 1.0f, dy = (y + 0.5f) / 16.0f - 1.0f;
            f32 u = (1.0f - sqrtf(dx * dx + dy * dy)) / 0.75f;
            u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
            light[(y / 4) * 8 * 32 + (x / 8) * 32 + (y % 4) * 8 + x % 8] = (u8) (255.0f * smooth(u));
        }
    }
    DCFlushRange(light, sizeof light);
}

/* The portrait's place on the screen: its mesh is 14.2 by 19 units, from its joint's middle right and down. */
static void place(const Door* d, f32* box)
{
    static const f32 corner[2][2] = { { 0.0f, -3.1f }, { 14.2f, -22.1f } };
    int i;
    HSD_JObjSetupMatrix(d->jobj);
    for (i = 0; i < 2; i++) {
        Vec3 p = { corner[i][0], corner[i][1], 0.0f }, at;
        PSMTXMultVec(d->jobj->mtx, &p, &p);
        lbVector_WorldToScreen(css.select, &p, &at, 0);
        box[i * 2] = at.x;
        box[i * 2 + 1] = at.y;
    }
}

static f32 bound(f32 v, f32 top)
{
    return v < 0.0f ? 0.0f : v > top ? top : v;
}

static void lights_dim(int k)   /* 255 as they are; less where the select darkens the door */
{
    HSD_LObj* l = css.lights;
    int i;
    for (i = 0; l != NULL && i < LIGHTS; i++, l = l->next) {
        l->color.r = (u8) (css.color[i].r * k / 255);
        l->color.g = (u8) (css.color[i].g * k / 255);
        l->color.b = (u8) (css.color[i].b * k / 255);
    }
}

static void fighter_draw(Door* d)
{
    /* The frame's top hides what is above 5% of the portrait, the name plate what is below 73%: the fighter is in
     * between. Every fighter's feet are on one line, the light's middle. */
    const f32 floor = 0.668f;
    const f32 size = d->body[0].model.size, height = seen[d->body[0].model.kind] * size * 1.06f;
    const int lit = d->how == TURNS && (css.ticks & 1) == 0;
    const f32 blend = d->blend < 1.0f ? smooth(d->blend) : 1.0f;
    /* The Ice Climbers' poses have the two apart by themselves; their idle doesn't. */
    const f32 pair = d->have.ckind == CKind_PopoNana ? 3.2f * size * (d->how == POSES ? 1.0f - blend : blend) : 0.0f;
    const int pose = d->how == POSES ? d->pose : POSED_WAIT, from = d->how == POSES ? POSED_WAIT : d->pose;
    const f32 frame = d->how == POSES ? d->frame : d->idle;
    f32 box[4], wide, half_h, half_w;
    HSD_RectF32 view;
    Vec3 eye, at;
    int i;
    place(d, box);
    wide = (box[2] - box[0]) / (box[3] - box[1]);
    at.x = eye.x = 0.0f;
    at.y = eye.y = (floor - 0.5f) * height;
    at.z = 0.0f;
    eye.z = height * 0.5f / 0.17632698f;   /* tan 10 */
    for (i = 0; i < 2 && d->body[i].model.root != NULL; i++) {
        PosedModel* m = &d->body[i].model;
        PosedScript script;
        mu_posed_script(m, pose, frame, &script);
        mu_posed_turn(m, d->angle * 0.017453292f, i == 0 ? -pair : pair);
        if (blend < 1.0f && m->tree[from] != NULL) {
            mu_posed_between(m, from, d->back, pose, frame, blend, &script);
        } else {
            mu_posed_set(m, pose, frame, &script);
        }
    }
    HSD_CObjSetEyePosition(css.eye, &eye);
    HSD_CObjSetInterest(css.eye, &at);
    HSD_CObjSetNear(css.eye, 1.0f);
    HSD_CObjSetFar(css.eye, 1000.0f);
    HSD_CObjSetPerspective(css.eye, 20.0f, wide);
    view.xmin = box[0];
    view.ymin = box[1];
    view.xmax = box[2];
    view.ymax = box[3];
    HSD_CObjSetViewportf(css.eye, &view);
    HSD_CObjSetScissorx4(css.eye, (u16) (bound(box[0], 640) + 0.5f), (u16) (bound(box[2], 640) + 0.5f),
                         (u16) (bound(box[1], 480) + 0.5f), (u16) (bound(box[3], 480) + 0.5f));
    HSD_CObjEndCurrent();
    if (HSD_CObjSetCurrent(css.eye)) {
        const GXColor none = { 0, 0, 0, 0 };
        HSD_FogSet(NULL);
        mu_posed_back(none);
        half_h = 990.0f * 0.17632698f;
        half_w = half_h * wide;
        if (lit) {
            const int kind = d->body[0].model.kind;   /* Donkey Kong's is a third larger in Smash 64 */
            const f32 wider = kind == Ft_Kind_Donkey || kind == Ft_Kind_Koopa || kind == Ft_Kind_Popo ? 1.29f : 1.0f;
            light_draw(half_w, half_h, 0.0f, -at.y / (height * 0.5f), 0.76f * wider, 0.15f * wider);
        }
        lights_dim(d->tint);
        HSD_LObj_803668EC(css.lights);
        HSD_LObjSetupInit(css.eye);
        for (i = 0; i < 2 && d->body[i].model.root != NULL; i++) {
            PosedScript script;
            mu_posed_script(&d->body[i].model, pose, frame, &script);
            if (!script.hidden) {
                mu_posed_draw(&d->body[i].model, pose, frame, &script, 1.0f);
            }
        }
        for (i = 0; i < 2 && d->body[i].model.root != NULL; i++) {
            mu_posed_fx_draw(d->body[i].fx);
        }
        mu_posed_fx_particles((int) (d - css.door));
        mu_posed_back(none);   /* the door's own parts go on over it */
        HSD_CObjEndCurrent();
    }
    /* the select's own camera, lights and fog again, in the middle of its doors' drawing */
    HSD_CObjSetCurrent(css.select);
    HSD_FogSet(css.fog);
    HSD_LObj_803668EC(css.select_lights);
    HSD_LObjSetupInit(css.select);
    HSD_StateInvalidate(-1);
}

static void door_info(void);
static HSD_DObjInfo door_dobj = { door_info };   /* set up again after each scene, when the game forgets its classes */

static void door_disp(HSD_DObj* dobj, Mtx vmtx, Mtx pmtx, u32 rendermode)
{
    HSD_JObj* const jobj = HSD_JObjGetCurrent();
    int i;
    for (i = 0; i < css.doors; i++) {
        Door* d = &css.door[i];
        if (d->dobj != dobj) {
            continue;
        }
        if (d->have.ckind >= 0 && (d->have.ckind == d->want.ckind || d->waited < PORTRAIT_AFTER)) {
            if (d->have.ckind == d->want.ckind) {
                fighter_draw(d);
                HSD_JObjSetCurrent(jobj);
                HSD_DObjSetCurrent(dobj);
                HSD_PObjClearMtxMark(NULL, 0);
            }
            return;
        }
        if (!d->failed && d->want.ckind >= 0 && d->waited < PORTRAIT_AFTER) {
            return;   /* on its way: empty for a moment rather than the portrait for one */
        }
        break;
    }
    hsdDObj.disp(dobj, vmtx, pmtx, rendermode);
}

static void door_info(void)
{
    hsdInitClassInfo(HSD_CLASS_INFO(&door_dobj), HSD_CLASS_INFO(&hsdDObj), "sysdolphin_base_library", "css64_dobj",
                     sizeof(HSD_DObjInfo), sizeof(HSD_DObj));
    door_dobj.disp = door_disp;
}

void mu_css64_leave(void)
{
    /* The models and files are the scene's memory, gone with it. */
    mu_posed_fx_leave();
    mu_posed_common(NULL);
    memset(&css, 0, sizeof css);
}

void mu_css64_enter(HSD_JObj* const* portraits, int doors, HSD_CObj* camera, HSD_LObj* lights, HSD_Fog* fog)
{
    void* const stage_lights = stage_info.map_plit;
    DISC_PTR(void)* tables;
    int i, size;
    mu_css64_leave();
    if (!(option() & 1) || (size = disc_file("PlCo.dat", NULL, 0)) == 0 || OSCheckHeap(HSD_GetHeap()) < size + SPARE) {
        return;
    }
    css.common = HSD_MemAlloc(OSRoundUp32B(size));
    if (css.common == NULL || disc_file("PlCo.dat", css.common, size) == 0 || HSD_ArchiveParse(&css.common_archive, css.common, size) == -1 ||
        (tables = HSD_ArchiveGetPublicAddress(&css.common_archive, "ftLoadCommonData")) == NULL)
    {
        return;
    }
    mu_posed_common((void* const*) tables);
    stage_info.map_plit = NULL;   /* the lights of a place that has none of its own */
    css.lights = lb_80011AC4(Ground_801C49B4());
    stage_info.map_plit = stage_lights;
    {
        HSD_LObj* l = css.lights;
        for (i = 0; l != NULL && i < LIGHTS; i++, l = l->next) {
            css.color[i] = l->color;
        }
    }
    mu_posed_fx_enter();
    css.eye = HSD_CObjAlloc();
    css.select = camera;
    css.select_lights = lights;
    css.fog = fog;
    css.doors = doors > DOORS ? DOORS : doors;
    css.dice = (u32) OSGetTime();
    light_make();
    for (i = 0; i < css.doors; i++) {
        Door* d = &css.door[i];
        HSD_DObj* o;
        d->want.ckind = d->have.ckind = -1;
        d->body[0].model.kind = d->body[1].model.kind = -1;
        d->tint = 255;
        d->blend = 1.0f;
        d->jobj = portraits[i];
        for (o = HSD_JObjGetDObj(portraits[i]); o != NULL && d->dobj == NULL; o = o->next) {
            if (o->mobj != NULL && o->mobj->tobj != NULL) {
                d->dobj = o;
                hsdChangeClass(o, &door_dobj);
            }
        }
    }
    css.on = 1;
}
