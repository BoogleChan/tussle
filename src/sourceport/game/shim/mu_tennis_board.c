/* Tennis Mode's score board (the user, 2026-12-21): "when a stock is taken during the freeze frame a ui appears changing
 * the score on the score board". The results screen's own player cards (GmRst, "pnlsce") rise over the frozen match, and
 * the points stand where "1st" does there. Its look is the mockup agreed on 2026-12-22,
 * tools/melee_mockup/examples/tennis-score/ (its LAY and times are this file's); docs/lobby-design-2026-12-18.md, "Tennis
 * Mode".
 *
 * - The cards fill the screen: two players the game's card larger, three and four a taller one (its joint 32 sets the
 *   height, so its corners keep their shape) with the fighter over the number. They open and close with the panel's own
 *   first frames, one after the other.
 * - On each the fighter itself, in the results screen's poses (mu_tennis_fighter.c). The number comes in as Tournament
 *   mode's round does (mu_tennis_letters.c), and behind the side that scored lands Tournament's mark of a win, the
 *   fighter's series emblem. The match's winner gets the results screen's crown and wreath, and Tournament's "Victory".
 * - Team Battle: teammates' cards stand together, whatever their ports, in the team's colour as the results screen has
 *   it. Free for all: the port's colour, or the player's own (mu_player_color).
 * - Deuce: Volleyball Mode's own sign (Akaneia's, mu_akaneia.c) goes by over the cards, with its camera and its sound.
 * - Game point: the "Warning: Challenger Approaching" screen's sign (NtAppro, gm/gmapproach.c) rolls in on the card of
 *   whoever is there, and its words after it, saying GAME POINT, on a strip in that screen's colours that fills the card to
 *   its frame. It stands there at later points while they still are. The agreed mockup:
 *   tools/melee_mockup/examples/tennis-game-point/ (2026-12-26).
 * - Everything is loaded at the match's setup, so nothing is read or made when the board comes up.
 * - Drawn from the score and the frames since the KO alone: no state of its own, nothing a rollback has to put back.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/lb/lbarchive.h>
#include <melee/pl/player.h>
#include <melee/sc/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjobject.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_akaneia.h"
#include "mu_tennis.h"

float mu_alpha_scale = 1.0f;

#define CARDS 4
#define JOINTS 73               /* the panel's joints up to the wreath */
#define PIXEL 0.0979151f        /* the units the text is laid out in, at the cards' depth (the mockup's) */
#define TEAM_GAP 1.6f           /* the space between teams */

/* The parts of a card, by their joints in the results panel (player 1's). */
enum { CARD, NAME, FACE, RING, CROWN, WREATH, ICON, PARTS };
static const u8 part_joint[PARTS] = { 30, 33, 66, 70, 71, 72, 25 };   /* the icon and P tag: + the port */
/* Each part's own scale there, and its place from the point the layout sets. */
static const struct { f32 scale, y, z; } part_own[PARTS] = {
    { 1.0f, 19.5f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 1.0f }, { 1.12f, 0.0f, 0.5f },
    { 1.12f, -0.1f, 0.5f }, { 1.12f, -1.58f, 1.5f }, { 1.0f, 0.15f, 0.0f },
};
#define WREATH_REST -3.2f     /* joint 72's height once it has come up */
#define WREATH_AT 5           /* the frame it has, and the crown is there */

/* x from the card's middle, y up from its bottom edge, size; in the results screen's units, all times S. */
typedef struct Place { f32 x, y, size; } Place;
typedef struct Layout {
    f32 S, H;
    Place face, ring;
    f32 number[4];            /* x, y, the digits' height, the widest they may be */
    f32 word[3];              /* "Game" inside the wreath: x, y, the widest */
    f32 emblem[2];            /* the most room it takes */
    Place wreath, crown;
    f32 game_point[4];        /* as number */
    f32 tag;
} Layout;
static const Layout layouts[3] = {
    { 2.1f, 12.8f, { -3.3f, 6.7f, 1.22f }, { 3.05f, 6.5f, 1.02f }, { 3.05f, 6.5f, 3.3f, 5.3f }, { 3.05f, 6.5f, 4.7f },
      { 5.8f, 9.0f }, { 3.05f, 4.4f, 0.95f }, { -3.12f, 12.9f, 1.0f }, { 3.05f, 2.75f, 1.0f, 6.0f }, 2.0f },
    { 1.41f, 21.8f, { 0.0f, 14.4f, 1.75f }, { 0.0f, 5.0f, 1.1f }, { 0.0f, 5.0f, 3.8f, 8.0f }, { 0.0f, 6.1f, 5.7f },
      { 11.0f, 8.0f }, { 0.0f, 4.4f, 1.15f }, { 0.0f, 21.6f, 1.1f }, { 0.0f, 1.35f, 0.95f, 9.0f }, 2.7f },
    { 1.06f, 31.0f, { 0.0f, 20.4f, 2.6f }, { 0.0f, 6.9f, 1.36f }, { 0.0f, 6.9f, 5.0f, 10.2f }, { 0.0f, 7.2f, 7.2f },
      { 11.6f, 10.5f }, { 0.0f, 5.9f, 1.4f }, { 0.0f, 30.8f, 1.25f }, { 0.0f, 1.9f, 1.25f, 11.0f }, 2.8f },
};
#define FACE_W 4.14f          /* the fighter's box, times the face's size */
#define FACE_H 6.56f

/* Tournament's emblems (GmTou3p model 2, joints 1-13) by what they look like: some stand off their own middle. */
#define EMBLEMS 13
static const struct { f32 x, y, w, h; } emblem_box[EMBLEMS] = {
    { -3.61f, 0.41f, 8.48f, 5.31f }, { -3.70f, 0.50f, 8.40f, 5.82f }, { -3.70f, 0.56f, 9.03f, 6.17f },
    { -4.30f, 0.70f, 8.44f, 6.91f }, { -3.00f, 1.00f, 6.46f, 7.89f }, { -2.63f, 0.72f, 6.24f, 6.27f },
    { -2.90f, 0.40f, 6.48f, 5.98f }, { -3.99f, 0.35f, 8.29f, 8.33f }, { -2.80f, 0.50f, 6.13f, 6.13f },
    { -3.00f, 0.80f, 6.13f, 6.18f }, { -3.18f, 0.72f, 6.69f, 6.65f }, { -3.02f, 0.61f, 5.56f, 6.22f },
    { -3.10f, 1.10f, 7.81f, 6.71f },
};
extern struct lbl_803DA0D0_t lbl_803DA0D0;   /* gm/gmtou_1.c: a character's emblem */

static struct {
    HSD_GObj* gobj;   /* NULL: no board (its file could not be read) */
    HSD_LObj* lights;
    int cards;
    f32 aspect;       /* 4:3, or wider in widescreen */
    f32 pixel;        /* pixels of 640x480 to a unit at the cards' depth, up and down */
    u8 slot[CARDS];
    HSD_JObj* part[CARDS][PARTS];
    HSD_JObj* emblem[CARDS];
    u8 emblem_of[CARDS];
    HSD_JObj* victory;
    HSD_JObj* deuce;
    HSD_CObj* deuce_camera;
    HSD_JObj *warn_mark, *warn_words;   /* game point's; NULL: the small "Game point" instead */
} board;

static f32 soft(f32 u)
{
    u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
    return u * u * (3.0f - 2.0f * u);
}

/* ---- the cards ---- */
typedef struct Joints { HSD_Joint* j[JOINTS]; HSD_AnimJoint* a[JOINTS]; HSD_MatAnimJoint* m[JOINTS]; int n; } Joints;

static void joints(HSD_Joint* j, HSD_AnimJoint* a, HSD_MatAnimJoint* m, Joints* to)
{
    for (; j != NULL && to->n < JOINTS;
         j = DP(j->next), a = a != NULL ? DP(a->next) : NULL, m = m != NULL ? DP(m->next) : NULL)
    {
        const int i = to->n++;
        to->j[i] = j;
        to->a[i] = a;
        to->m[i] = m;
        joints(DP(j->child), a != NULL ? DP(a->child) : NULL, m != NULL ? DP(m->child) : NULL, to);
    }
}

static HSD_JObj* part_make(HSD_Joint* j, HSD_AnimJoint* a, HSD_MatAnimJoint* m, f32 frame, int hide)
{
    HSD_JObj* jobj = HSD_JObjLoadJoint(j);
    HSD_DObj* d;
    int k = 0;
    HSD_JObjAddAnimAll(jobj, a, m, NULL);
    HSD_JObjReqAnimAll(jobj, frame);
    HSD_JObjAnimAll(jobj);
    HSD_JObjClearFlagsAll(jobj, JOBJ_HIDDEN);
    for (d = jobj->u.dobj; d != NULL; d = d->next, k++) {
        if (k < hide) {
            d->flags |= DOBJ_HIDDEN;
        }
        d->mobj->rendermode |= RENDER_XLU | RENDER_ZMODE_ALWAYS | RENDER_NO_ZUPDATE;   /* over the match, whatever its depth */
    }
    return jobj;
}

static void* model_of(SceneDesc* scene, int i, Joints* to)
{
    DynamicModelDesc* model = DP(DP(scene->models)[i]);
    memset(to, 0, sizeof *to);
    joints(DP(model->joint), DISC_NULL(model->anims) ? NULL : DP(DP(model->anims)[0]),
           DISC_NULL(model->matanims) ? NULL : DP(DP(model->matanims)[0]), to);
    return model;
}

/* Tournament mode's parts: each card's emblem and the word "Victory". */
static void tournament(void)
{
    SceneDesc* scene = NULL;
    Joints* all;
    int i;
    lbArchive_80016DBC("GmTou3p", (void*) &scene, "ScGamTour_scene_data", NULL);
    if (scene == NULL) {
        OSReport("tennis: no emblems (GmTou3p)\n");
        return;
    }
    all = HSD_MemAlloc(sizeof *all);
    model_of(scene, 2, all);
    for (i = 1; i <= EMBLEMS && i < all->n; i++) {
        DISC_SET(all->j[i]->next, NULL);   /* this copy of the file is the board's */
    }
    for (i = 0; i < board.cards; i++) {
        /* its table counts Zelda and Sheik as one, and leaves out Ganondorf, who has Zelda's */
        int character = Player_GetPlayerCharacter(board.slot[i]), e;
        character = character == CKind_Seak ? CKind_Zelda : character > CKind_Seak ? character - 1 : character;
        e = character < 0 ? EMBLEMS : lbl_803DA0D0.icon_model_map[character < 0x18 ? character : CKind_Zelda];
        if (e < EMBLEMS && e + 1 < all->n) {
            board.emblem[i] = part_make(all->j[e + 1], NULL, all->m[e + 1], 0.0f, 0);
            board.emblem_of[i] = (u8) e;
        }
    }
    model_of(scene, 0, all);
    if (all->n > 4) {
        DISC_SET(all->j[4]->next, NULL);
        board.victory = part_make(all->j[4], NULL, all->m[4], 0.0f, 0);
    }
    HSD_Free(all);
}

/* Volleyball's deuce sign. Over the match whatever its depth, like the rest. */
static void deuce_make(void)
{
    HSD_Joint* joint;
    HSD_AnimJoint* anim;
    HSD_CObjDesc* camera;
    HSD_JObj* j;
    if (!mu_akaneia_deuce(&joint, &anim, &camera)) {
        OSReport("tennis: no deuce sign\n");
        return;
    }
    board.deuce = HSD_JObjLoadJoint(joint);
    HSD_JObjAddAnimAll(board.deuce, anim, NULL, NULL);
    for (j = board.deuce->child; j != NULL; j = j->next) {
        HSD_DObj* d;
        for (d = j->u.dobj; d != NULL; d = d->next) {
            d->mobj->rendermode |= RENDER_XLU | RENDER_ZMODE_ALWAYS | RENDER_NO_ZUPDATE;
        }
    }
    board.deuce_camera = lb_80013B14(&camera->perspective);
    HSD_CObjSetAspect(board.deuce_camera, board.aspect);
}

/* ---- game point's warning ----
 * The challenger screen's words are one picture (184x96, I4): WARNING, and under it CHALLENGER and APPROACHING. GAME POINT is
 * put there in letters cut from those two lines; M and T, which they don't have, in the same strokes. */
#define WORDS_W 184
#define WORDS_H 96
#define LETTER_H 13
#define LINE_W 145            /* the nine letters 3 apart, the space 9 */

static int words_get(const u8* p, int x, int y)   /* I4 in blocks of 8x8 */
{
    const u8 v = p[((y >> 3) * (WORDS_W / 8) + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
    return x & 1 ? v & 15 : v >> 4;
}

static void words_set(u8* p, int x, int y, int v)
{
    u8* at = &p[((y >> 3) * (WORDS_W / 8) + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
    *at = (u8) (x & 1 ? (*at & 0xF0) | v : (*at & 0x0F) | v << 4);
}

static f32 letter_m(int x, int y)
{
    const f32 a = 2.0f + y * 0.55f;   /* its two strokes to the middle, as N's one */
    f32 v = 0.0f;
    int k;
    if (x < 4 || x >= 12) {
        return 15.0f;
    }
    for (k = 0; k < 2 && y < 9; k++) {
        f32 d = x - (k ? 12.5f - a : a) - 0.3f;
        d = 2.4f - (d < 0.0f ? -d : d);
        d = d > 1.0f ? 1.0f : d;
        v = d > v ? d : v;
    }
    return 15.0f * v;
}

static void cubic_at(f32 at, int n, int* i, f32* w)   /* Catmull-Rom: four neighbours, the edge's repeated */
{
    const int k = at < 0.0f ? -1 : (int) at;
    const f32 t = at - k;
    int q;
    for (q = 0; q < 4; q++) {
        const int j = k + q - 1;
        i[q] = j < 0 ? 0 : j >= n ? n - 1 : j;
    }
    w[0] = ((-t + 2.0f) * t - 1.0f) * t * 0.5f;
    w[1] = ((3.0f * t - 5.0f) * t * t + 2.0f) * 0.5f;
    w[2] = ((-3.0f * t + 4.0f) * t + 1.0f) * t * 0.5f;
    w[3] = (t - 1.0f) * t * t * 0.5f;
}

static void words_write(u8* p)
{
    enum { TO_X = 2, TO_Y = 66, TO_W = 156, TO_H = 18, M = -1, T = -2, SPACE = -3 };
    static const struct { s16 x, y, w; } cut[10] = {   /* where each letter stands in the picture */
        { 112, 61, 13 }, { 34, 61, 14 }, { M, 0, 16 }, { 80, 61, 12 }, { SPACE, 0, 6 },
        { 18, 82, 13 }, { 66, 82, 13 }, { 133, 82, 4 }, { 95, 61, 14 }, { T, 0, 13 },
    };
    f32* line = HSD_MemAlloc(LETTER_H * LINE_W * sizeof *line);
    int i, x, y, at = 0;
    memset(line, 0, LETTER_H * LINE_W * sizeof *line);
    for (i = 0; i < 10; at += cut[i++].w + 3) {
        for (y = 0; y < LETTER_H && cut[i].x != SPACE; y++) {
            for (x = 0; x < cut[i].w; x++) {
                line[y * LINE_W + at + x] = cut[i].x == M ? letter_m(x, y)
                    : cut[i].x == T ? (y < 3 || (x >= 5 && x < 9) ? 15.0f : 0.0f)
                    : (f32) words_get(p, cut[i].x + x, cut[i].y + y);
            }
        }
    }
    for (y = 58; y < WORDS_H; y++) {
        for (x = 0; x < WORDS_W; x++) {
            words_set(p, x, y, 0);
        }
    }
    for (y = 0; y < TO_H; y++) {
        int iy[4], ix[4], q, r;
        f32 wy[4], wx[4];
        cubic_at((y + 0.5f) * LETTER_H / TO_H - 0.5f, LETTER_H, iy, wy);
        for (x = 0; x < TO_W; x++) {
            f32 v = 0.5f;
            cubic_at((x + 0.5f) * LINE_W / TO_W - 0.5f, LINE_W, ix, wx);
            for (q = 0; q < 4; q++) {
                for (r = 0; r < 4; r++) {
                    v += wy[q] * wx[r] * line[iy[q] * LINE_W + ix[r]];
                }
            }
            words_set(p, TO_X + x, TO_Y + y, v < 0.0f ? 0 : v > 15.0f ? 15 : (int) v);
        }
    }
    HSD_Free(line);
}

static void warning_make(void)
{
    SceneDesc* scene = NULL;
    Joints* all;
    lbArchive_80016DBC("NtAppro", (void*) &scene, "ScNtcApproach_scene_data", NULL);
    if (scene == NULL) {
        OSReport("tennis: no warning (NtAppro)\n");
        return;
    }
    all = HSD_MemAlloc(sizeof *all);
    model_of(scene, 0, all);
    if (all->n > 11) {
        HSD_JObj *mark, *words;
        HSD_DObj* d;
        HSD_ImageDesc* image;
        DISC_SET(all->j[10]->next, NULL);   /* this copy of the file is the board's */
        mark = part_make(all->j[10], all->a[10], NULL, 0.0f, 0);
        words = part_make(all->j[11], NULL, NULL, 0.0f, 0);
        /* the ring's picture puts its own opacity in place of the material's: with it instead, so it goes with the card */
        for (d = mark->u.dobj; d != NULL; d = d->next) {
            HSD_TObj* t = d->mobj->tobj;
            if (t != NULL && tobj_alphamap(t) != TEX_ALPHAMAP_MODULATE) {
                t->flags = (t->flags & ~TEX_ALPHAMAP_MASK) | TEX_ALPHAMAP_MODULATE;
                HSD_MObjCompileTev(d->mobj);
            }
        }
        image = words->u.dobj->mobj->tobj->imagedesc;
        if (image->width == WORDS_W && image->height == WORDS_H && image->format == GX_TF_I4) {
            words_write(DP(image->image_ptr));
            DCStoreRange(DP(image->image_ptr), WORDS_W * WORDS_H / 2);
            board.warn_mark = mark;
            board.warn_words = words;
        } else {
            OSReport("tennis: no warning (its words are another picture)\n");
        }
    }
    HSD_Free(all);
}

static void board_draw(HSD_GObj* gobj, intptr_t pass);

void mu_tennis_board_make(void)
{
    memset(&board, 0, sizeof board);
    mu_tennis_fighters_clear();
}

/* The match's fighters are made (mu_tennis_spawned): their cards. */
void mu_tennis_board_cards(void)
{
    SceneDesc* scene = NULL;
    HSD_CameraDescPerspective* camera;
    HSD_CObj* cobj;
    Joints* all;
    Vec3 eye;
    int i, k, side, teams = gm_8016B168();
    mu_tennis_board_make();
    /* By port; in Team Battle by team, then port: teammates together. */
    for (side = 0; side < (teams ? TENNIS_PLAYERS : 1); side++) {
        for (i = 0; i < TENNIS_PLAYERS; i++) {
            const int kind = Player_GetPlayerSlotType(i);
            if ((kind == Gm_PKind_Human || kind == Gm_PKind_Cpu) && (!teams || mu_tennis_side(i) == side) &&
                board.cards < CARDS)
            {
                board.slot[board.cards++] = (u8) i;
            }
        }
    }
    if (board.cards < 2) {
        return;
    }
    lbArchive_80016DBC("GmRst", (void*) &scene, "pnlsce", NULL);
    if (scene == NULL) {
        OSReport("tennis: no score board (GmRst)\n");
        return;
    }
    all = HSD_MemAlloc(sizeof *all);
    model_of(scene, 0, all);
    if (all->n < JOINTS) {
        OSReport("tennis: no score board (GmRst has %d joints)\n", all->n);
        HSD_Free(all);
        return;
    }
    for (k = 0; k < PARTS; k++) {   /* each part on its own: this copy of the file is the board's */
        for (i = 0; i < (k == ICON ? CARDS : 1); i++) {
            DISC_SET(all->j[part_joint[k] + i]->next, NULL);
        }
    }
    DISC_SET(all->j[70]->child, NULL);
    for (i = 0; i < board.cards; i++) {
        const int slot = board.slot[i];
        const int character = Player_GetPlayerCharacter(slot), form = Player_80036394(slot);
        for (k = 0; k < PARTS; k++) {
            const int j = part_joint[k] + (k == ICON ? slot & 3 : 0);
            f32 frame = 24.0f;   /* the panel standing still */
            if (k == CARD) {
                frame = 1.0f + (f32) (u8) gm_80160854((u8) slot, Player_GetTeam(slot), teams ? 1 : 0,
                                                      Player_GetPlayerSlotType(slot));
            } else if (k == NAME) {
                frame = gm_80168B34(character, form, 0);
            } else if (k == ICON) {
                frame = gm_80168B34(character, form, Player_GetCostumeId(slot));
            }
            board.part[i][k] = part_make(all->j[j], k == WREATH ? all->a[j] : NULL, all->m[j], frame,
                                         k == FACE ? 2 : k == RING ? 1 : 0);   /* the face: its frame alone */
        }
        mu_tennis_fighter_make(i, slot);
    }
    HSD_Free(all);
    tournament();
    mu_tennis_letters_make();
    board.lights = lb_80011AC4(DP(scene->lights));
    camera = &DP(DP(scene->cameras)[0].desc)->perspective;
    cobj = lb_80013B14(camera);
    HSD_CObjSetFov(cobj, 25.0f);
    board.aspect = mu_widescreen() ? 16.0f / 9.0f : 4.0f / 3.0f;
    HSD_CObjSetAspect(cobj, board.aspect);
    deuce_make();
    warning_make();
    HSD_CObjGetEyePosition(cobj, &eye);
    board.pixel = 240.0f / (eye.z * 0.22169466f);   /* tan 12.5 */
    board.gobj = GObj_Create(0x13, 0x14, 0);
    HSD_GObjObject_80390A70(board.gobj, HSD_GObj_CameraKind, cobj);
    GObj_SetupGXLinkMax(board.gobj, board_draw, 9);   /* just after the match display (8) */
}

float mu_tennis_hud(void)
{
    int age;
    const TennisScore* score;
    if (mu_hazard_placing()) {
        return 0.0f;   /* the cards are where the percents would be */
    }
    if (board.gobj == NULL || (score = mu_tennis_score(&age)) == NULL) {
        return 1.0f;
    }
    return 1.0f - soft((age - BOARD_IN) / 8.0f) * (1.0f - soft((age - score->out - 4) / 10.0f));
}

/* ---- flat drawing at the cards' depth: x, y in PIXELs from the top left of 640x480 ---- */
static void flat_begin(void)
{
    Mtx view;
    HSD_StateSetZMode(GX_FALSE, GX_NEVER, GX_FALSE);
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
    GXSetCurrentMtx(0);
    GXLoadPosMtxImm(view, 0);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_DISABLE, GX_PTIDENTITY);
    HSD_StateSetNumChans(0);
    GXClearVtxDesc();
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_RGBA6, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_POS_XYZ, GX_RGBA6, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, GX_NEVER);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
}

static void flat_end(void)
{
    HSD_StateInvalidate(-1);
}

/* War Mode's LAST, beside a player's only stock (if/ifstock.c): on the match display's own camera, x and y the middle it had
 * at 18 high; at 14 it moves left by half of what it lost, to keep its place by the icon. */
void mu_war_letters(void)
{
    mu_tennis_letters_of("0LAST");
}

void mu_war_last_draw(f32 x, f32 y, f32 size, f32 alpha, int enter)
{
    static const f32 gold[3] = { 1.0f, 0.8f, 0.0f };   /* Tournament's selection box's */
    flat_begin();
    mu_tennis_letters("LAST", 320.0f + x / PIXEL - 7.5f * size, 240.0f - y / PIXEL, 14.0f * size, 62.0f * size, gold, alpha, (f32) enter);
    flat_end();
}

void mu_tennis_quad(f32 x0, f32 y0, f32 x1, f32 y1)
{
    x0 = (x0 - 320.0f) * PIXEL;
    x1 = (x1 - 320.0f) * PIXEL;
    y0 = (240.0f - y0) * PIXEL;
    y1 = (240.0f - y1) * PIXEL;
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, 0.0f);
    GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(x1, y0, 0.0f);
    GXTexCoord2f32(1.0f, 0.0f);
    GXPosition3f32(x1, y1, 0.0f);
    GXTexCoord2f32(1.0f, 1.0f);
    GXPosition3f32(x0, y1, 0.0f);
    GXTexCoord2f32(0.0f, 1.0f);
    GXEnd();
}

/* ---- the board ---- */
static void part_draw(int card, int k, f32 x, f32 y, f32 size, f32 alpha)
{
    HSD_JObj* j = board.part[card][k];
    if (alpha <= 0.002f) {
        return;
    }
    HSD_JObjSetTranslateX(j, x);
    HSD_JObjSetTranslateY(j, y + size * part_own[k].y);
    HSD_JObjSetTranslateZ(j, part_own[k].z);
    HSD_JObjSetScaleX(j, size * part_own[k].scale);
    HSD_JObjSetScaleY(j, size * part_own[k].scale);
    mu_alpha_scale = alpha > 1.0f ? 1.0f : alpha;
    HSD_JObjDispAll(j, NULL, 7, 0);
    mu_alpha_scale = 1.0f;
}

static const char* points(const TennisSide* t)
{
    static const char* const read[4] = { "0", "15", "30", "40" };
    return t->ad ? "Ad" : read[t->points & 3];
}

static void frame_set(HSD_JObj* j, f32 frame)
{
    HSD_JObjReqAnimAll(j, frame);
    HSD_JObjAnimAll(j);
    HSD_JObjClearFlagsAll(j, JOBJ_HIDDEN);
}

/* Drawing stays inside a box (x0 y0 - x1 y1, units) until scissor_off. */
static void scissor_on(const f32* box)
{
    const f32 wide = 640.0f / 480.0f / board.aspect;
    f32 x0 = 320.0f + box[0] * board.pixel * wide, x1 = 320.0f + box[2] * board.pixel * wide;
    f32 y0 = 240.0f - box[3] * board.pixel, y1 = 240.0f - box[1] * board.pixel;
    x0 = x0 < 0.0f ? 0.0f : x0;
    x1 = x1 > 640.0f ? 640.0f : x1;
    y0 = y0 < 0.0f ? 0.0f : y0;
    y1 = y1 > 480.0f ? 480.0f : y1;
    GXSetScissor((u32) x0, (u32) y0, (u32) (x1 - x0), (u32) (y1 - y0));
}

static void scissor_off(void)
{
    GXSetScissor(0, 0, 640, 480);
}

/* Tournament's mark of a win (fn_801985D4, fn_80198824): the emblem from three times its size down to its place in 10
 * frames, white as it lands. It stays inside its card (x0 y0 - x1 y1), twice as strong as there, where it lies on black. */
static void emblem_draw(int card, f32 c, f32 x, f32 y, f32 w, f32 h, const f32* box, f32 alpha)
{
    HSD_JObj* j = board.emblem[card];
    const f32 f = c < 19.0f ? c : 19.0f;
    const int e = board.emblem_of[card];
    f32 z, own;
    if (j == NULL) {
        return;
    }
    z = w / emblem_box[e].w < h / emblem_box[e].h ? w / emblem_box[e].w : h / emblem_box[e].h;
    if (c < 10.0f) {
        z *= 3.0f - 0.2f * c;
    }
    frame_set(j, f);
    HSD_JObjSetTranslateX(j, x - emblem_box[e].x * z);
    HSD_JObjSetTranslateY(j, y - emblem_box[e].y * z);
    HSD_JObjSetTranslateZ(j, 0.0f);
    HSD_JObjSetScaleX(j, z);
    HSD_JObjSetScaleY(j, z);
    own = j->u.dobj->mobj->mat->alpha;
    scissor_on(box);
    mu_alpha_scale = own * 2.0f * alpha > 1.0f ? 1.0f / own : 2.0f * alpha;
    HSD_JObjDispAll(j, NULL, 7, 0);
    mu_alpha_scale = 1.0f;
    scissor_off();
}

static GXColor back_color(int card, int teams)   /* behind the fighter: the results screen's, or the player's own */
{
    static const u8 port[5][3] = { { 84, 1, 11 }, { 1, 60, 89 }, { 64, 128, 128 }, { 6, 78, 1 }, { 64, 64, 64 } };
    const int slot = board.slot[card];
    u8 c = (u8) gm_80160854((u8) slot, Player_GetTeam(slot), teams ? 1 : 0, Player_GetPlayerSlotType(slot));
    unsigned char r, g, b;
    GXColor out;
    c = c > 8 ? 4 : c > 4 ? c - 5 : c;   /* 5-8: a CPU in a team, in the team's colour */
    out.r = port[c][0];
    out.g = port[c][1];
    out.b = port[c][2];
    out.a = 255;
    if (!teams && mu_player_color(slot, &r, &g, &b)) {
        out.r = (u8) (r * 2 / 5);
        out.g = (u8) (g * 2 / 5);
        out.b = (u8) (b * 2 / 5);
    }
    return out;
}

static void lights_set(void)
{
    HSD_LObj_803668EC(board.lights);
    HSD_LObjSetupInit(HSD_CObjGetCurrent());
}

static void fill(f32 x0, f32 y0, f32 x1, f32 y1)   /* units */
{
    mu_tennis_quad(320.0f + x0 / PIXEL, 240.0f - y1 / PIXEL, 320.0f + x1 / PIXEL, 240.0f - y0 / PIXEL);
}

/* Game point's warning on a card: f frames since it came, x the card's middle, base its bottom edge, n cards. The sign's
 * roll, and the times both take to come in from the left, are the challenger screen's own. */
static void warning_draw(f32 f, f32 x, f32 base, int n, f32 S, f32 on)
{
    static const struct { f32 low, size; } strip[3] = { { 0.75f, 0.64f }, { 7.5f, 0.56f }, { 10.0f, 0.42f } };
    static const GXColor plates[3] = { { 16, 16, 89, 255 }, { 183, 85, 0, 255 }, { 89, 89, 89, 255 } };   /* that screen's */
    /* Inside the card's frame, times S: its sides (the left one is a little further out), and with two players its bottom,
     * whose two feet reach lower and slope up between them. */
    enum { ROWS = 10 };
    const f32 side = 6.38f * S, out = 0.18f * S, foot = 0.5f, floor = 0.98f, half = 6.6f;
    const f32 z = strip[n - 2].size, y = base + strip[n - 2].low * S + half * z, top = y + half * z;
    const f32 under = n == 2 ? base + floor * S : y - half * z, x0 = x - side - out, x1 = x + side, from = -side - 10.0f * z;
    const f32 mark = f < 10.0f ? f / 10.0f : 1.0f, words = f < 20.0f ? 0.0f : f < 40.0f ? (f - 20.0f) / 20.0f : 1.0f;
    const f32 alpha = on * soft(f / 8.0f);
    const f32 box[4] = { x0, n == 2 ? base : under, x1, top };
    int k, i;
    scissor_on(box);
    flat_begin();
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    for (k = 0; k < 3; k++) {
        GXColor color = plates[k];
        color.a = (u8) (255.0f * alpha);
        GXSetTevColor(GX_TEVREG0, color);
        if (k == 0) {
            fill(x0, n == 2 ? under : under + 0.55f, x1, top - 0.55f);
            for (i = 0; i < ROWS && n == 2; i++) {   /* the feet */
                const f32 u = (i + 0.5f) / ROWS, h = (floor - foot) / ROWS, y0 = base + (foot + i * h) * S;
                const f32 in = (4.5f - 0.6f * u) * S, end = side - (u < 1.0f / 1.4f ? 0.5f * (1.0f - 1.4f * u) : 0.0f) * S;
                fill(x - end - out, y0, x - in, y0 + h * S);
                fill(x + in, y0, x + end, y0 + h * S);
            }
        } else {   /* its edges; with two players the card's frame is the lower one */
            const f32 a = k == 1 ? 0.0f : 0.25f, b = k == 1 ? 0.25f : 0.55f;
            fill(x0, top - b, x1, top - a);
            if (n != 2) {
                fill(x0, under + a, x1, under + b);
            }
        }
    }
    flat_end();
    HSD_JObjReqAnimAll(board.warn_mark, f < 99.0f ? f : 99.0f);
    HSD_JObjAnimAll(board.warn_mark);
    mu_alpha_scale = alpha;
    for (k = 0; k < 2; k++) {
        HSD_JObj* j = k ? board.warn_mark : board.warn_words;
        HSD_JObjSetTranslateX(j, x + from + ((k ? 8.2f : -5.3f) * z - from) * (k ? mark : words));
        HSD_JObjSetTranslateY(j, y);
        HSD_JObjSetTranslateZ(j, 0.0f);
        HSD_JObjSetScaleX(j, z);
        HSD_JObjSetScaleY(j, z);
        HSD_JObjDispAll(j, NULL, 7, 0);
    }
    mu_alpha_scale = 1.0f;
    scissor_off();
}

static void board_draw(HSD_GObj* gobj, intptr_t pass)
{
    static const f32 white[3] = { 1.0f, 1.0f, 1.0f };
    int age, i, breaks[CARDS] = { 0 }, teams = gm_8016B168(), winners = 0;
    const TennisScore* score = mu_tennis_score(&age);
    const int n = board.cards;
    const Layout* L = &layouts[n - 2];
    const f32 S = L->S, c = (f32) (age - BOARD_CHANGE), wide = 640.0f / 480.0f / board.aspect;
    f32 dim, middle = 0.0f;
    if (score == NULL || age < BOARD_IN || !HSD_CObjSetCurrent(gobj->hsd_obj)) {
        return;
    }
    dim = soft((age - BOARD_IN) / 10.0f) * (1.0f - soft((age - score->out) / (f32) BOARD_LEAVE));
    flat_begin();
    {
        GXColor shade = { 0, 0, 0, 0 };   /* the match behind the cards */
        shade.a = (u8) (255.0f * 0.55f * dim);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
        GXSetTevColor(GX_TEVREG0, shade);
        mu_tennis_quad(-400.0f, -100.0f, 1040.0f, 580.0f);
    }
    flat_end();
    lights_set();
    for (i = 1; i < n; i++) {
        breaks[i] = breaks[i - 1] + (teams && mu_tennis_side(board.slot[i]) != mu_tennis_side(board.slot[i - 1]));
    }
    for (i = 0; i < n; i++) {
        const int slot = board.slot[i], side = mu_tennis_side(slot);
        const TennisSide *was = &score->was[side], *now = &score->now[side];
        const f32 x = (i - (n - 1) / 2.0f) * 13.4f * S + (breaks[i] - breaks[n - 1] / 2.0f) * TEAM_GAP;
        const f32 a = (f32) (age - BOARD_IN - i * BOARD_STAGGER);
        f32 gone = (age - score->out - i * BOARD_STAGGER) / (f32) (BOARD_LEAVE - (n - 1) * BOARD_STAGGER);
        const int mine = side == score->scorer, won = mine && score->won;
        /* a card's bottom edge: its tag above it, its name below; "Victory" goes under them */
        const f32 base = -(L->H + 2.0f) / 2.0f * S + (score->won ? 18.0f * PIXEL : 0.0f);
        f32 f, rise, alpha, up, on;
        if (won) {
            middle += x;
            winners++;
        }
        if (a < 0.0f) {
            continue;
        }
        gone = gone < 0.0f ? 0.0f : gone > 1.0f ? 1.0f : gone;
        f = (a < 24.0f ? a : 24.0f) * (1.0f - gone);   /* the panel's own first frames; it closes with them backwards */
        rise = f < 5.0f ? 1.8f * (f - 5.0f) * S : 0.0f;
        alpha = 1.0f - soft(gone * 2.5f);
        up = alpha * soft((a - 8.0f) / 8.0f);
        on = alpha * soft((a - 12.0f) / 8.0f);
#define AT_X(p) (x + (p).x * S)
#define AT_Y(p) (base + (p).y * S)
#define PX(v) (320.0f + (v) / PIXEL)
#define PY(v) (240.0f - (v) / PIXEL)
        mu_player_color_dobj(board.part[i][CARD], slot, 0, 255);   /* the player's own colour; never in Team Battle */
        {   /* the card rises and opens to its height */
            HSD_JObj* end = board.part[i][CARD]->child->next;   /* joint 32 */
            const f32 open = f < 8.0f ? f / 10.0f : 0.8f + (f - 8.0f) / 20.0f;
            HSD_JObjSetTranslateY(end, -16.0f + (L->H - 3.8f) * (open > 1.0f ? 1.0f : open));
        }
        part_draw(i, CARD, x, base + rise, S, soft(f / 4.0f));
        part_draw(i, NAME, x, base + rise - 0.6f * S, S, alpha * soft(f / 4.0f));
        if (mine && c >= 0.0f) {   /* behind everything on the card */
            const f32 box[4] = { x - 6.2f * S, base + 0.6f * S, x + 6.2f * S, base + (L->H - 0.6f) * S };
            emblem_draw(i, c, x + L->number[0] * S, base + L->number[1] * S, L->emblem[0] * S, L->emblem[1] * S, box, alpha);
        }
        part_draw(i, RING, AT_X(L->ring), AT_Y(L->ring), S * L->ring.size, up);
        part_draw(i, FACE, AT_X(L->face), AT_Y(L->face), S * L->face.size, up);
        {   /* the fighter: a victory pose, or clapping, each from another place in it */
            const f32 w = FACE_W * 0.5f * S * L->face.size, h = FACE_H * 0.5f * S * L->face.size;
            f32 box[4];
            box[0] = 320.0f + (AT_X(L->face) - w) * board.pixel * wide;
            box[1] = 240.0f - (AT_Y(L->face) + h) * board.pixel;
            box[2] = 320.0f + (AT_X(L->face) + w) * board.pixel * wide;
            box[3] = 240.0f - (AT_Y(L->face) - h) * board.pixel;
            HSD_CObjEndCurrent();
            mu_tennis_fighter_draw(i, score->kind[slot], mine ? score->pose[slot] : 0, mine ? a : a + slot * 13, box,
                                   FACE_W / FACE_H, back_color(i, teams), alpha * soft((a - 6.0f) / 8.0f));
            HSD_CObjSetCurrent(gobj->hsd_obj);
            lights_set();
        }
        part_draw(i, ICON, x, base + (L->H + L->tag) * S, S, up);
        if (on <= 0.0f) {
            continue;
        }
        if (won && c >= 0.0f) {   /* the match's winner: the results screen's wreath and crown, as they come in there */
            HSD_JObj* wreath = board.part[i][WREATH];
            frame_set(wreath, c);
            part_draw(i, WREATH, AT_X(L->wreath),
                      AT_Y(L->wreath) + S * L->wreath.size * part_own[WREATH].scale *
                                            (HSD_JObjGetTranslationY(wreath) - WREATH_REST),
                      S * L->wreath.size, alpha);
            if (c >= WREATH_AT) {
                frame_set(board.part[i][CROWN], c);
                part_draw(i, CROWN, AT_X(L->crown), AT_Y(L->crown), S * L->crown.size, alpha);
            }
        }
        {
            const char *before = points(was), *after = won ? "Game" : points(now);   /* the others keep their points */
            const int word = won && c >= 0.0f, same = c < 0.0f || strcmp(before, after) == 0;
            const f32* at = word ? L->word : L->number;
            /* game point is called when its number has come in */
            const int warns = score->warns && board.warn_mark != NULL;
            const int call = now->game && !score->won ? c >= 20.0f || was->game : was->game && c < 0.0f;
            flat_begin();
            mu_tennis_letters(same ? before : after, PX(x + at[0] * S), PY(base + at[1] * S), L->number[2] * S / PIXEL,
                              (word ? L->word[2] : L->number[3]) * S / PIXEL, white, on, same ? -1.0f : c);
            if (call && !warns) {   /* in the two colours Tournament's doors call "STAND BY" in */
                const f32 t = (age % 10) / 5.0f, u = t < 1.0f ? t : 2.0f - t;
                const f32 color[3] = { 0.711f + 0.187f * u, 0.784f + 0.166f * u, 1.0f };
                const f32* gp = L->game_point;
                mu_tennis_letters("Game point", PX(x + gp[0] * S), PY(base + gp[1] * S), gp[2] * S / PIXEL,
                                  gp[3] * S / PIXEL, color, on, -1.0f);
            }
            flat_end();
            if (call && warns && (was->game || age >= WARN_IN)) {   /* there since an earlier point: it stands */
                warning_draw(was->game ? 99.0f : (f32) (age - WARN_IN), x, base, n, S, on);
            }
        }
    }
    if (winners > 0 && c >= 10.0f && board.victory != NULL) {   /* Tournament's own "Victory", under the winner or team */
        const f32 z = n > 2 ? 0.56f : 0.68f, edge = 300.0f * PIXEL - 14.1f * z;
        HSD_JObj* j = board.victory;
        middle /= winners;
        middle = middle < -edge ? -edge : middle > edge ? edge : middle;
        frame_set(j, c < 19.0f ? c : 19.0f);
        HSD_JObjSetTranslateX(j, middle);
        HSD_JObjSetTranslateY(j, -(n > 2 ? 197.0f : 186.0f) * PIXEL);
        HSD_JObjSetScaleX(j, z);
        HSD_JObjSetScaleY(j, z);
        mu_alpha_scale = dim;
        HSD_JObjDispAll(j, NULL, 7, 0);
        mu_alpha_scale = 1.0f;
    }
    HSD_CObjEndCurrent();
    if (score->deuce && board.deuce != NULL && age >= DEUCE_IN && age < DEUCE_IN + DEUCE_LONG &&
        HSD_CObjSetCurrent(board.deuce_camera))
    {
        frame_set(board.deuce, (f32) (age - DEUCE_IN));
        HSD_JObjDispAll(board.deuce, NULL, 7, 0);
        HSD_CObjEndCurrent();
    }
}
