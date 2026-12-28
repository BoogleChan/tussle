/* Hazard Mode's pieces, what they do (mu_hazard.c has the rules).
 *
 * - What one can stand on: the stage's collision is read with room at its end for the pieces' (mu_hazard_lines,
 *   gr/ground.c): a joint with four lines each, a box from its top left corner as a clock goes. A line that isn't used is
 *   off. They move as a stage's own moving parts do: the last place, the new one, and everyone on them comes along.
 * - What hurts is an item each, as Volleyball Mode's ball is one: the game's own hits, shields and hitlag. It has no
 *   picture; mu_hazard_models.c draws the pieces.
 * - What shocks whoever touches it does it the target tests' way: gr/ground.c Ground_801C5700 asks mu_hazard_touch.
 * - The barrels are the game's own (ft/ftcoll.c), as Smashketball's; oil is the floor Flat Zone's oil makes; the mine, the
 *   Bob-omb, the bumper and the Freezie are the game's own items, made at Go.
 * - Speeds, waits and distances are the stages' own (their files' yakumono_param and animations), in the stage's units.
 *
 * Where everything is comes from hz_live, the frames since this point's Go, and this file's statics: nothing from the
 * game's random list. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <melee/ef/efsync.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftdevice.h>
#include <melee/ft/ftlib.h>
#include <melee/ft/kinds/ftCommon/forward.h>
#include <melee/ft/kinds/ftCommon/ftCo_BarrelWait.h>
#include <melee/ft/types.h>
#include <melee/gm/gmvs.h>
#include <melee/gr/grdynamicattr.h>
#include <melee/gr/ground.h>
#include <melee/gr/stage.h>
#include <melee/gr/types.h>
#include <melee/it/inlines.h>
#include <melee/it/itcoll.h>
#include <melee/it/item.h>
#include <melee/it/it_2725.h>
#include <melee/it/it_26B1.h>
#include <melee/it/kinds/itbombhei.h>
#include <melee/it/kinds/itflipper.h>
#include <melee/it/kinds/itmsbomb.h>
#include <melee/it/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbcollision.h>
#include <melee/mp/mpcoll.h>
#include <melee/mp/mplib.h>
#include <melee/mp/types.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <mu_work.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/jobj.h>
#include "mu_hazard.h"

extern float floorf(float);

#define ITEM_KIND 0xD2            /* what it calls itself once made, as Volleyball Mode's ball */
#define FAR 9000.0F               /* where a piece that isn't there has its lines: no two in one place */
#define BRICK_AWAY 400
#define SPIN_AWAY 324
#define BOMB_AWAY 600
#define BARREL_HOLD 479
#define BARREL_REACH 15.0F
#define N64_WAY 118.0F            /* as far as it goes to each side */
#define SFX_BARREL_IN 0x129
#define SFX_BARREL_OUT 0x12A
#define SFX_BOOM 0x74             /* a Bob-omb's */
#define SFX_BREAK 0xBA            /* a block's (gr/grinishie1.c, where its own bank isn't loaded) */

HzPiece hz_piece[HZ_SLOTS];

/* ---- its lines ---- */

enum { OWN_LINES = 1536, OWN_VERTS = 2048, OWN_JOINTS = 256 };   /* what mp/mplib.c has room for */

static struct {
    _Alignas(32) MapLine line[OWN_LINES];
    struct DISC_STRUCT { f32 x, y; } vert[OWN_VERTS];
    MapJoint joint[OWN_JOINTS];
    MapCollData coll;
}* c_at;
#define C (*c_at)
MU_WORK(hazard_lines, c_at)

static int line0 = -1, vert0, joint0;   /* the pieces' first; -1: the stage has no room for them */

struct MapCollData* mu_hazard_lines(struct MapCollData* own)
{
    const f32 scale = 1.0F / Ground_801C0498();
    int i, k, n, start;
    if (!mu_hazard_now() || own == NULL || own == &C.coll) {
        return own;
    }
    line0 = -1;
    if (own->line_count + HZ_SLOTS * 4 > OWN_LINES || own->vert_count + HZ_SLOTS * 4 > OWN_VERTS ||
        own->joint_count + HZ_SLOTS > OWN_JOINTS)
    {
        OSReport("hazard: no room for the pieces' lines (%d, %d, %d)\n", own->line_count, own->vert_count, own->joint_count);
        return own;
    }
    memcpy(&C.coll, own, sizeof C.coll);
    memcpy(C.line, DP(own->lines), sizeof(MapLine) * (size_t) own->line_count);
    memcpy(C.vert, DP(own->verts), sizeof C.vert[0] * (size_t) own->vert_count);
    memcpy(C.joint, DP(own->joints), sizeof(MapJoint) * (size_t) own->joint_count);
    line0 = own->line_count;
    vert0 = own->vert_count;
    joint0 = own->joint_count;
    n = own->ranges[MapLineGroup_Dynamic].count;
    start = own->ranges[MapLineGroup_Dynamic].start;
    if (n == 0) {
        start = line0;
    } else if (start + n != line0) {
        OSReport("hazard: the stage's moving lines aren't its last (%d + %d of %d)\n", start, n, line0);
        line0 = -1;
        return own;
    }
    for (i = 0; i < HZ_SLOTS; i++) {
        MapJoint* j = &C.joint[joint0 + i];
        const f32 x = FAR + 100.0F * (f32) i, y = FAR;
        static const f32 at[4][2] = { { 0, 0 }, { 10, 0 }, { 10, -10 }, { 0, -10 } };
        memset(j, 0, sizeof *j);
        for (k = 0; k < MapLineGroup_Dynamic; k++) {
            j->ranges[k].start = own->ranges[k].start;
        }
        j->ranges[MapLineGroup_Dynamic].start = (s16) (line0 + i * 4);
        j->ranges[MapLineGroup_Dynamic].count = 4;
        j->vtx_start = (s16) (vert0 + i * 4);
        j->vtx_count = 4;
        j->left_bound = (x - 30.0F) * scale;
        j->right_bound = (x + 40.0F) * scale;
        j->top_bound = (y + 30.0F) * scale;
        j->bottom_bound = (y - 40.0F) * scale;
        for (k = 0; k < 4; k++) {
            static const u16 kind[4] = { CollLine_Floor, CollLine_RightWall, CollLine_Ceiling, CollLine_LeftWall };
            MapLine* m = &C.line[line0 + i * 4 + k];
            memset(m, 0, sizeof *m);
            C.vert[vert0 + i * 4 + k].x = (x + at[k][0]) * scale;
            C.vert[vert0 + i * 4 + k].y = (y + at[k][1]) * scale;
            m->v0_idx = (u16) (vert0 + i * 4 + k);
            m->v1_idx = (u16) (vert0 + i * 4 + (k + 1) % 4);
            m->prev_id0 = m->next_id0 = m->prev_id1 = m->next_id1 = -1;
            m->hi_flags = kind[k];
            m->lo_flags = mp_Terrain_LightMetal;
        }
    }
    DISC_SET(C.coll.verts, (Vec2_BE*) C.vert);
    DISC_SET(C.coll.lines, C.line);
    DISC_SET(C.coll.joints, C.joint);
    C.coll.vert_count = vert0 + HZ_SLOTS * 4;
    C.coll.line_count = line0 + HZ_SLOTS * 4;
    C.coll.joint_count = joint0 + HZ_SLOTS;
    C.coll.ranges[MapLineGroup_Dynamic].start = (s16) start;
    C.coll.ranges[MapLineGroup_Dynamic].count = (s16) (n + HZ_SLOTS * 4);
    return &C.coll;
}

static f32 load_drop(const HzPiece* q)   /* the scales, once they have fallen */
{
    return q->way ? q->v : 0.0F;
}

static void corners(const HzPiece* q, f32 (*v)[2])   /* where its four points are now */
{
    const HzKind* k = &hz_kind[q->kind];
    const f32 x = q->x + q->dx, y = q->y + (k->solid == HZP_PULLEY ? 0.0F : q->dy);
    f32 w = k->w * 0.5F, h = k->h * 0.5F, t;
    if (k->solid == HZP_PULLEY) {   /* its two sides, the left one down as the right one goes up */
        const f32 mid = y + k->floor_y - load_drop(q);
        v[0][0] = x - w;
        v[1][0] = x - w + k->floor_w;
        v[0][1] = v[1][1] = mid + q->dy;
        v[2][0] = x + w - k->floor_w;
        v[3][0] = x + w;
        v[2][1] = v[3][1] = mid - q->dy;
        return;
    }
    if (k->flags & HZF_QUARTER && q->turn % 180 != 0) {
        const f32 was = w;
        w = h;
        h = was;
    }
    if (q->kind == HZ_FLAME) {   /* it has eight sides: the box that is off by the least, 1.2 inside them and 1.7 out at the corners */
        w = h = 7.0F;
    }
    t = h;
    if (k->floor_w > 0.0F) {
        w = k->floor_w * 0.5F;
        t = k->floor_y;
    }
    v[0][0] = v[3][0] = x - w;
    v[1][0] = v[2][0] = x + w;
    v[0][1] = v[1][1] = y + t;
    v[2][1] = v[3][1] = y - (k->solid == HZP_SOLID ? h : -t + 1.0F);
    if (q->kind == HZ_TILT) {
        const f32 c = cosf(q->tip), s = sinf(q->tip);
        v[0][0] = v[3][0] = x - w * c - t * s;
        v[1][0] = v[2][0] = x + w * c - t * s;
        v[0][1] = y - w * s + t * c;
        v[1][1] = y + w * s + t * c;
        v[2][1] = v[1][1] - 1.0F;
        v[3][1] = v[0][1] - 1.0F;
    }
    if (k->flags & HZF_SPIN && !(k->flags & HZF_QUARTER) && q->turn != 0) {   /* the game sees by itself which side is a floor now */
        const f32 a = (f32) q->turn * 0.017453292F, c = cosf(a), s = sinf(a);
        int i;
        for (i = 0; i < 4; i++) {
            const f32 px = v[i][0] - x, py = v[i][1] - y;
            v[i][0] = x + px * c - py * s;
            v[i][1] = y + px * s + py * c;
        }
    }
}

/* The pulleys' second side is line 1 (its points 2 and 3): the lines between two points that aren't floors stay off. */
static void lines_wire(int slot)
{
    const HzPiece* q = &hz_piece[slot];
    const int solid = q->on ? hz_kind[q->kind].solid : HZP_NONE;
    CollLine* line = &mpGetGroundCollLine()[line0 + slot * 4];
    int k;
    for (k = 0; k < 4; k++) {
        MapLine* m = &C.line[line0 + slot * 4 + k];
        const int first = line0 + slot * 4, used = solid == HZP_SOLID || (solid == HZP_THROUGH && k == 0) ||
                                                  (solid == HZP_PULLEY && (k == 0 || k == 2));
        m->v0_idx = (u16) (vert0 + slot * 4 + k);
        m->v1_idx = (u16) (vert0 + slot * 4 + (k + 1) % 4);
        m->prev_id0 = m->next_id0 = -1;
        m->lo_flags = mp_Terrain_LightMetal;
        if (solid == HZP_SOLID) {
            m->prev_id0 = (s16) (first + (k + 3) % 4);
            m->next_id0 = (s16) (first + (k + 1) % 4);
        } else if (used) {
            m->lo_flags = (u16) ((q->kind == HZ_WIDE ? 0 : LINE_FLAG_PLATFORM) | (q->kind == HZ_CLOUD ? mp_Terrain_Snow : mp_Terrain_Wood));
        }
        line[k].flags = (line[k].flags & ~(LINE_FLAG_ENABLED | LINE_FLAG_PLATFORM)) | (used ? LINE_FLAG_ENABLED : 0) |
                        (m->lo_flags & LINE_FLAG_PLATFORM);
    }
}

/* Its lines go where it is; start: from nowhere, so nobody is carried. */
static void lines_move(int slot, int start)
{
    const HzPiece* q = &hz_piece[slot];
    CollVtx* v = &mpGetGroundCollVtx()[vert0 + slot * 4];
    CollJoint* joint = &mpGetGroundCollJoint()[joint0 + slot];
    f32 to[4][2];
    int k, moved = start;
    if (!q->on || hz_kind[q->kind].solid == HZP_NONE) {
        return;
    }
    corners(q, to);
    for (k = 0; k < 4; k++) {
        moved |= v[k].pos.x != to[k][0] || v[k].pos.y != to[k][1] || v[k].x10 != v[k].pos.x || v[k].x14 != v[k].pos.y;
        v[k].x10 = start ? to[k][0] : v[k].pos.x;
        v[k].x14 = start ? to[k][1] : v[k].pos.y;
        v[k].pos.x = to[k][0];
        v[k].pos.y = to[k][1];
    }
    if (moved) {
        joint->flags |= CollJoint_B8;
        if (start) {
            joint->bounding_min.x = joint->bounding_max.x = to[0][0];
            joint->bounding_min.y = joint->bounding_max.y = to[0][1];
        }
        mpColl_804D64AC += 1;
        mpLib_80055E24(joint0 + slot);
        mpJointUpdateBounding(joint0 + slot);
    }
}

static void lines_show(int slot, int on)
{
    if (line0 < 0) {
        return;
    }
    if (on) {
        lines_move(slot, 1);
        mpJointUnhide(joint0 + slot);
        lines_wire(slot);   /* what isn't used was shown with the rest */
    } else {
        mpJointHide(joint0 + slot);
    }
    mpColl_804D64AC += 1;
    mpLib_80055E24(joint0 + slot);
}

/* ---- the floors under things ---- */

static int is_floor(const CollLine* l)
{
    return (l->flags & (LINE_FLAG_ENABLED | LINE_FLAG_HIDDEN)) == LINE_FLAG_ENABLED && l->flags & CollLine_Floor &&
           !(l->x0->hi_flags & LINE_FLAG_EMPTY);
}

static int line_count(void)
{
    return line0 >= 0 ? line0 + HZ_SLOTS * 4 : stage_info.coll_data->line_count;
}

/* Is x over this floor, and how high is it there? */
static int floor_at(int line, f32 x, f32* y)
{
    const CollLine* l = &mpGetGroundCollLine()[line];
    const CollVtx *a = &mpGetGroundCollVtx()[l->x0->v0_idx], *b = &mpGetGroundCollVtx()[l->x0->v1_idx];
    if (x < a->pos.x || x > b->pos.x || b->pos.x - a->pos.x < 0.01F) {
        return 0;
    }
    *y = a->pos.y + (b->pos.y - a->pos.y) * (x - a->pos.x) / (b->pos.x - a->pos.x);
    return 1;
}

int hz_floor_under(f32 x, f32 y, f32* top)
{
    const CollLine* l = mpGetGroundCollLine();
    const int n = line_count();
    int i, best = -1;
    f32 at;
    for (i = 0; i < n; i++) {
        if (is_floor(&l[i]) && floor_at(i, x, &at) && at <= y + 6.0F && (best < 0 || at > *top)) {
            best = i;
            *top = at;
        }
    }
    return best;
}

void hz_floor_keep(HzPiece* q)
{
    if (q->line >= 0) {
        q->along = q->x - mpGetGroundCollVtx()[mpGetGroundCollLine()[q->line].x0->v0_idx].pos.x;
    }
}

/* What a piece stands on has moved: it comes along. 0: its floor is gone. */
static int stand(HzPiece* q)
{
    const CollLine* l = &mpGetGroundCollLine()[q->line];
    f32 x, y;
    if (!is_floor(l)) {
        return 0;
    }
    x = mpGetGroundCollVtx()[l->x0->v0_idx].pos.x + q->along;
    if (!floor_at(q->line, x, &y)) {
        return 0;
    }
    q->x = x;
    q->y = y + hz_kind[q->kind].h * 0.5F;
    return 1;
}

/* Its outline, as it is turned: a box with its corners cut. */
int hz_shape(int kind, int dir, int turn, f32 x, f32 y, f32 (*to)[2])
{
    const HzKind* k = &hz_kind[kind];
    const f32 w = k->w * 0.5F, h = k->h * 0.5F, a = k->flags & HZF_SPIN ? (f32) turn * 0.017453292F : 0.0F, c = cosf(a), s = sinf(a);
    const f32 at[HZ_SHAPE][2] = { { w, h - k->cut[0] },  { w - k->cut[0], h },  { -w + k->cut[1], h }, { -w, h - k->cut[1] },
                                  { -w, -h + k->cut[2] }, { -w + k->cut[2], -h }, { w - k->cut[3], -h }, { w, -h + k->cut[3] } };
    int i;
    for (i = 0; i < HZ_SHAPE; i++) {
        const f32 px = dir < 0 ? -at[i][0] : at[i][0], py = at[i][1];
        to[i][0] = x + px * c - py * s;
        to[i][1] = y + px * s + py * c;
    }
    return HZ_SHAPE;
}

static int apart(const f32 (*a)[2], int n, const f32 (*b)[2], int m)   /* by a line along one of a's sides */
{
    int i, k;
    for (i = 0; i < n; i++) {
        const f32 *p = a[i], *q = a[(i + 1) % n];
        const f32 nx = q[1] - p[1], ny = p[0] - q[0], size = sqrtf(nx * nx + ny * ny);
        f32 lo[2] = { 1e9F, 1e9F }, hi[2] = { -1e9F, -1e9F };
        if (size < 0.01F) {
            continue;
        }
        for (k = 0; k < n + m; k++) {
            const f32* v = k < n ? a[k] : b[k - n];
            const f32 d = (v[0] * nx + v[1] * ny) / size;
            const int of = k >= n;
            lo[of] = d < lo[of] ? d : lo[of];
            hi[of] = d > hi[of] ? d : hi[of];
        }
        if (lo[0] > hi[1] - 0.05F || lo[1] > hi[0] - 0.05F) {   /* touching is apart */
            return 1;
        }
    }
    return 0;
}

int hz_shapes_meet(const f32 (*a)[2], int n, const f32 (*b)[2], int m)
{
    return !apart(a, n, b, m) && !apart(b, m, a, n);
}

/* Is the stage where this outline would be? One that stands may have a floor's slope in its foot. */
const char* hz_stage_in_way(const f32 (*shape)[2], int stands)
{
    const CollLine* l = mpGetGroundCollLine();
    const CollVtx* v = mpGetGroundCollVtx();
    const int n = line0 >= 0 ? line0 : stage_info.coll_data->line_count;
    f32 own[HZ_SHAPE][2], x0 = 1e9F, x1 = -1e9F, y0 = 1e9F, y1 = -1e9F, x, above = 1.0e9F;
    int i, solid = 0;
    for (i = 0; i < HZ_SHAPE; i++) {
        x0 = shape[i][0] < x0 ? shape[i][0] : x0;
        x1 = shape[i][0] > x1 ? shape[i][0] : x1;
        y0 = shape[i][1] < y0 ? shape[i][1] : y0;
        y1 = shape[i][1] > y1 ? shape[i][1] : y1;
    }
    if (stands) {
        y0 = y0 + 2.5F > y1 - 0.2F ? y1 - 0.2F : y0 + 2.5F;
    }
    for (i = 0; i < HZ_SHAPE; i++) {
        own[i][0] = shape[i][0];
        own[i][1] = shape[i][1] < y0 ? y0 : shape[i][1];
    }
    x = (x0 + x1) * 0.5F;
    for (i = 0; i < n; i++) {
        const CollVtx *a, *b;
        if ((l[i].flags & (LINE_FLAG_ENABLED | LINE_FLAG_HIDDEN)) != LINE_FLAG_ENABLED || l[i].x0->hi_flags & LINE_FLAG_EMPTY) {
            continue;
        }
        a = &v[l[i].x0->v0_idx];
        b = &v[l[i].x0->v1_idx];
        if (!((a->pos.x < x0 && b->pos.x < x0) || (a->pos.x > x1 && b->pos.x > x1) || (a->pos.y < y0 && b->pos.y < y0) ||
              (a->pos.y > y1 && b->pos.y > y1)))
        {
            const f32 line[2][2] = { { a->pos.x, a->pos.y }, { b->pos.x, b->pos.y } };
            if (hz_shapes_meet((const f32 (*)[2]) own, HZ_SHAPE, line, 2)) {
                return l[i].x0->lo_flags & LINE_FLAG_PLATFORM ? "Through a platform." : "Inside the stage.";
            }
        }
        if (!(l[i].x0->lo_flags & LINE_FLAG_PLATFORM)) {   /* walls too: a steep underside is one */
            const f32 lx = a->pos.x < b->pos.x ? a->pos.x : b->pos.x, rx = a->pos.x < b->pos.x ? b->pos.x : a->pos.x;
            if (x >= lx && x <= rx && rx - lx > 0.01F) {   /* the first thing over it: a floor's underside, so it is in the ground */
                const f32 at = a->pos.y + (b->pos.y - a->pos.y) * (x - a->pos.x) / (b->pos.x - a->pos.x);
                if (at > y1 + 0.05F && at < above) {
                    above = at;
                    solid = l[i].flags & CollLine_Floor || (!(l[i].flags & CollLine_Ceiling) && b->pos.x > a->pos.x);   /* the ground is on a line's right */
                }
            }
        }
    }
    return solid ? "Inside the stage." : NULL;
}

/* ---- who is about ---- */

typedef struct Who { HSD_GObj* gobj; Fighter* fp; } Who;

static int everyone(Who* to)
{
    HSD_GObj* g;
    int n = 0;
    for (g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL && n < HZ_PLAYERS * 2; g = g->next) {
        Fighter* fp = GET_FIGHTER(g);
        if (!fp->is_sleeping && !(fp->motion_id >= ftCo_MS_DeadDown && fp->motion_id < ftCo_MS_Sleep)) {
            to[n].gobj = g;
            to[n++].fp = fp;
        }
    }
    return n;
}

static int near_to(const Who* who, int n, f32 x, f32 y, f32 rx, f32 ry)
{
    int i;
    for (i = 0; i < n; i++) {
        if (fabsf(who[i].fp->cur_pos.x - x) < rx && fabsf(who[i].fp->cur_pos.y + 5.0F - y) < ry) {
            return 1;
        }
    }
    return 0;
}

typedef struct Load { int any; f32 left, right, turn; } Load;   /* what stands on it: on each side, and how hard it turns it */

static Load ridden(int slot, const Who* who, int n)   /* q->ridden counts the frames since someone did */
{
    HzPiece* q = &hz_piece[slot];
    Load l;
    int i;
    memset(&l, 0, sizeof l);
    for (i = 0; i < n; i++) {
        const Fighter* fp = who[i].fp;
        const int line = fp->coll_data.floor.index - line0 - slot * 4;
        if (fp->ground_or_air == GA_Ground && line >= 0 && line < 4) {
            const f32 off = fp->cur_pos.x - q->x - q->dx, weight = fp->co_attrs.weight;
            const int lands = fp->cur_anim_frame < 1.0F && ((fp->motion_id >= ftCo_MS_Landing && fp->motion_id <= ftCo_MS_LandingFallSpecial) ||
                                                           (fp->motion_id >= ftCo_MS_LandingAirN && fp->motion_id <= ftCo_MS_LandingAirLw));
            const f32 pull = (weight - 40.0F) * (lands ? 8.0F : 1.0F);   /* gr/grinishie1.c */
            l.any = 1;
            if (off < 0.0F) {
                l.left += pull;
            } else {
                l.right += pull;
            }
            if (fabsf(off) > 4.0F) {   /* gr/grrcruise.c */
                l.turn += -off * (weight < 1000.0F ? weight : 1000.0F) / 1000.0F;
            }
        }
    }
    q->ridden = (s16) (l.any ? 0 : q->ridden < 9999 ? q->ridden + 1 : q->ridden);
    return l;
}

/* Was the block hit: by an attack, or (bump) a head against its underside? */
static int block_hit(int slot, const Who* who, int n, int bump)
{
    const HzPiece* q = &hz_piece[slot];
    const HzKind* k = &hz_kind[q->kind];
    int i, h;
    for (i = 0; i < n; i++) {
        const Fighter* fp = who[i].fp;
        if (bump && fp->coll_data.env_flags & Collide_CeilingMask && fp->coll_data.ceiling.index == line0 + slot * 4 + 2) {
            return 1;
        }
        for (h = 0; h < 4; h++) {
            const HitCapsule* hit = &fp->x914[h];
            if (hit->state != HitCapsule_Disabled && hit->element != HitElement_Catch && hit->element != HitElement_Inert &&
                fabsf(hit->x4C.x - q->x) < k->w * 0.5F + hit->scale && fabsf(hit->x4C.y - q->y) < k->h * 0.5F + hit->scale)
            {
                return 1;
            }
        }
    }
    return 0;
}

/* The way from one point to another: is a wall, a floor from above or a ceiling in it? skip: a piece's own lines. */
static int in_way(f32 x0, f32 y0, f32 x1, f32 y1, int skip)
{
    const CollLine* l = mpGetGroundCollLine();
    const CollVtx* v = mpGetGroundCollVtx();
    const int n = line_count();
    int i;
    for (i = 0; i < n; i++) {
        const CollVtx *a, *b;
        f32 dx, dy, p, q;
        if ((l[i].flags & (LINE_FLAG_ENABLED | LINE_FLAG_HIDDEN)) != LINE_FLAG_ENABLED || l[i].x0->hi_flags & LINE_FLAG_EMPTY ||
            (i >= line0 + skip * 4 && i < line0 + skip * 4 + 4 && line0 >= 0) || (l[i].x0->lo_flags & LINE_FLAG_PLATFORM && y1 >= y0))
        {
            continue;
        }
        a = &v[l[i].x0->v0_idx];
        b = &v[l[i].x0->v1_idx];
        dx = b->pos.x - a->pos.x;
        dy = b->pos.y - a->pos.y;
        p = dx * (y0 - a->pos.y) - dy * (x0 - a->pos.x);
        q = dx * (y1 - a->pos.y) - dy * (x1 - a->pos.x);
        if ((p > 0.0F) == (q > 0.0F)) {
            continue;
        }
        p = (x1 - x0) * (a->pos.y - y0) - (y1 - y0) * (a->pos.x - x0);
        q = (x1 - x0) * (b->pos.y - y0) - (y1 - y0) * (b->pos.x - x0);
        if ((p > 0.0F) != (q > 0.0F)) {
            return 1;
        }
    }
    return 0;
}

/* ---- effects ---- */

void hz_dust(f32 x, f32 y)
{
    Vec3 at;
    at.x = x;
    at.y = y;
    at.z = 0.0F;
    efSync_Spawn(0x442, NULL, &at);   /* a target breaking, and Mushroom Kingdom's blocks */
}

static int pan(const HzPiece* q)
{
    const int p = 0x40 + (int) (q->x * 0.35F);
    return p < 0x10 ? 0x10 : p > 0x70 ? 0x70 : p;
}

static void effect(int id, f32 x, f32 y)
{
    Vec3 at;
    at.x = x;
    at.y = y;
    at.z = 0.0F;
    efSync_Spawn(id, NULL, &at);
}

/* ---- where the Klaptrap is ---- */

enum { KLAP_WAIT = 60, KLAP_EVERY = 300, KLAP_FROM = 139, KLAP_TO = 214 };

/* Its jaws every fourth frame of its higher leap, from the middle of it: gr/grgarden.c's map 3, joint 8. */
static const f32 klap_way[20][2] = {
    { -41.6F, -23.7F }, { -35.0F, -19.5F }, { -29.7F, -15.1F }, { -25.5F, -10.9F }, { -22.0F, -6.5F }, { -17.1F, -3.4F }, { -15.2F, -1.9F },
    { -9.0F, -2.9F }, { -5.1F, -0.1F }, { -2.4F, 2.2F }, { 4.9F, 0.3F }, { 6.7F, -1.3F }, { 8.9F, -1.7F }, { 15.9F, -2.2F }, { 19.0F, -0.9F },
    { 21.1F, -2.6F }, { 26.9F, -11.9F }, { 32.4F, -18.0F }, { 35.1F, -25.5F }, { 39.3F, -27.9F }
};

int hz_klap_frame(void)
{
    const int f = hz_live < KLAP_WAIT ? -1 : KLAP_FROM + (hz_live - KLAP_WAIT) % KLAP_EVERY;
    return f > KLAP_TO ? -1 : f;
}

/* ---- what is seen ---- */

f32 hz_seen(const HzPiece* q)
{
    const f32 faint = 0.35F;
    if (hz_live <= 0) {
        return 1.0F;
    }
    switch (q->kind) {
    case HZ_KLAP: {
        const int f = hz_klap_frame();
        return f < 0 ? faint : f < KLAP_FROM + 8 ? (f32) (f - KLAP_FROM + 1) / 8.0F : f > KLAP_TO - 8 ? (f32) (KLAP_TO - f + 1) / 9.0F : 1.0F;
    }
    case HZ_BILL:
        return q->way == BILL_GONE ? faint : q->way == BILL_BLAST ? 0.0F : q->way == BILL_WAIT ? faint + (1.0F - faint) * (f32) q->t / 60.0F : 1.0F;
    case HZ_TOOLS:
        return q->way == 0 && q->t < 30 ? faint : 1.0F;
    case HZ_CLOUD:
        return q->way == 1 ? 1.0F - (f32) q->t / 99.0F : q->way == 2 ? 0.0F : q->way == 3 ? (f32) q->t / 100.0F : 1.0F;
    case HZ_MINE:
    case HZ_BOBOMB:
    case HZ_BUMPER:
    case HZ_FREEZE:      /* the game's own item is there in its place */
        return q->spent ? 0.0F : 1.0F;
    case HZ_SPIN:
        return 1.0F;
    default:
        return q->away && q->kind != HZ_TILT && !(q->kind == HZ_DONUT && q->way == DONUT_FALL) && !(q->kind == HZ_PULLEY && q->t < 120)
                   ? 0.0F
                   : q->back > 0 && q->back >> 2 & 1 ? 0.25F : 1.0F;
    }
}

/* ---- what hurts: an item each ---- */

typedef struct ItemOwn { int slot, set; } ItemOwn;   /* set: which of its hits are on */

static ItemOwn* vars(Item* ip)
{
    return (ItemOwn*) &ip->xDD4_itemVar;
}

static Article article;
static ItemAttr attr;

static bool no(HSD_GObj* gobj)
{
    (void) gobj;
    return false;
}

static void nothing(HSD_GObj* gobj)
{
    (void) gobj;
}

static void hit_on(HSD_GObj* gobj, int h, const HzHit* k)
{
    Item* ip = GET_ITEM(gobj);
    HitCapsule* hit = &ip->x5D4_hitboxes[h].hit;
    if (hit->state != HitCapsule_Disabled) {
        return;
    }
    hit->x4 = 0;                       /* one group: a fighter is hit by one of them */
    hit->state = HitCapsule_Enabled;
    ip->xDC8_word.flags.x16 = 1;
    ip->xDAA_flag.b2 = 0;
    hit->jobj = GET_JOBJ(gobj);
    hit->kb_angle = k->angle;
    hit->x24 = k->growth;
    hit->x28 = k->fixed;
    hit->x2C = k->base;
    hit->element = k->element;
    hit->x34 = 0;
    hit->sfx_severity = k->loud;
    hit->sfx_kind = k->sound;
    hit->x40_b0 = hit->x40_b1 = 0;     /* attacks don't clash with it */
    hit->x40_b2 = hit->x40_b3 = 1;     /* whoever stands, whoever is in the air */
    hit->x40_b4 = 0;
    hit->x41_b4 = hit->x41_b5 = hit->x41_b6 = hit->x41_b7 = 0;
    hit->x42_b0 = hit->x42_b1 = hit->x42_b2 = hit->x42_b3 = hit->x42_b4 = 0;
    hit->x42_b5 = 1;
    hit->x42_b6 = hit->x42_b7 = 0;
    hit->x43_b1 = 0;
    it_80272460(hit, k->damage, gobj);
    it_8026FCF8(ip, hit);              /* nobody has been hit */
}

static void hit_put(HSD_GObj* gobj, int h, f32 x, f32 y, f32 r)   /* in the stage's units, from the item's middle */
{
    HitCapsule* hit = &GET_ITEM(gobj)->x5D4_hitboxes[h].hit;
    hit->b_offset.x = x;
    hit->b_offset.y = y;
    hit->b_offset.z = 0.0F;
    hit->scale = r;
}

static void hit_off(HSD_GObj* gobj, int h)
{
    lbColl_80008428(&GET_ITEM(gobj)->x5D4_hitboxes[h].hit);
}

static void hits_again(HSD_GObj* gobj)
{
    Item* ip = GET_ITEM(gobj);
    int h;
    for (h = 0; h < 4; h++) {
        if (ip->x5D4_hitboxes[h].hit.state != HitCapsule_Disabled) {
            it_8026FCF8(ip, &ip->x5D4_hitboxes[h].hit);
        }
    }
}

/* A Bullet Bill's end, gr/grcastle.c: ten small ones, every other frame, then the large one. */
static const HzHit bill_small = { 0.0F, 0.0F, 30.0F, 3, 180, 30, 0, 0, HitElement_Fire, 1, 5 };
static const HzHit bill_large = { 0.0F, 0.0F, 36.0F, 30, 361, 100, 0, 80, HitElement_Fire, 2, 5 };

/* The hits it has in this frame; *set: another number for others. */
static int hits_now(const HzPiece* q, const HzHit** to, int* set)
{
    const HzKind* k = &hz_kind[q->kind];
    int on = 1;
    *set = 0;
    *to = q->weak ? k->weak : k->hit;
    switch (q->kind) {
    case HZ_KLAP:
        on = hz_klap_frame() >= 0;
        break;
    case HZ_BILL:
        if (q->way == BILL_BLAST) {
            *to = q->t < 20 ? &bill_small : &bill_large;
            *set = q->t < 20 ? 1 + q->t : 50;
            on = q->t < 20 ? (q->t & 1) == 0 : q->t < 24;
        } else {
            on = q->way != BILL_GONE && q->way != BILL_WAIT;
        }
        break;
    case HZ_TOOLS:
        on = q->way > 0;
        break;
    case HZ_BOMB:
        on = q->spent > 0 && q->spent <= 3;
        break;
    default:
        break;
    }
    return hz_live <= 0 || !on ? 0 : q->weak ? k->weaks : k->hits;
}

/* A turned still sends whom it hits the way its attack points now. The game picks left or right by which side of the item they
 * are on, so the item stands well back on the other side, and the angle has the rest. An upright one is the attack's own. */
#define BACK 50.0F

static f32 hit_angle(const HzPiece* q, const HzHit* e)   /* the way it sends them, in the stage's degrees */
{
    const f32 own = e->angle == 361 ? 45.0F : (f32) e->angle;   /* 361: the game's own choice, 45 in the air */
    const f32 out = e->x < hz_kind[q->kind].root ? 180.0F - own : own;   /* behind the fighter: the other way */
    return (q->dir < 0 ? 180.0F - out : out) + (f32) q->turn;
}

static int still_turned(const HzPiece* q)
{
    return hz_kind[q->kind].cat == HZC_FIGHTER && q->turn != 0;
}

static f32 item_x(const HzPiece* q)   /* where the item is, from the piece's middle */
{
    if (still_turned(q)) {
        const HzKind* k = &hz_kind[q->kind];
        return cosf(hit_angle(q, q->weak ? k->weak : k->hit) * 0.017453292F) < -0.01F ? BACK : -BACK;
    }
    return hz_kind[q->kind].root * (f32) q->dir;
}

static void still_hit(HSD_GObj* gobj, const HzPiece* q, int h, const HzHit* e)
{
    const f32 a = (f32) q->turn * 0.017453292F, c = cosf(a), s = sinf(a), x = e->x * (f32) q->dir, off = item_x(q);
    HzHit now = *e;
    const f32 way = hit_angle(q, e);
    now.angle = (s16) (((int) (off > 0.0F ? 180.0F - way : way) + 720) % 360);
    hit_put(gobj, h, x * c - e->y * s - off, x * s + e->y * c, e->r);
    hit_on(gobj, h, &now);
}

static void hurts(HSD_GObj* gobj, HzPiece* q)
{
    const HzKind* k = &hz_kind[q->kind];
    ItemOwn* own = vars(GET_ITEM(gobj));
    const HzHit* e;
    int h, set;
    const int n = hits_now(q, &e, &set);
    if (own->set != set) {
        for (h = 0; h < 4; h++) {
            hit_off(gobj, h);
        }
        own->set = set;
    }
    for (h = 0; h < 4; h++) {
        if (h < n && still_turned(q)) {
            still_hit(gobj, q, h, &e[h]);
        } else if (h < n) {
            hit_put(gobj, h, (e[h].x - k->root) * (f32) q->dir, e[h].y, e[h].r);
            hit_on(gobj, h, &e[h]);
        } else {
            hit_off(gobj, h);
        }
    }
}

static bool item_anim(HSD_GObj* gobj)
{
    Item* ip = GET_ITEM(gobj);
    HzPiece* q = &hz_piece[vars(ip)->slot];
    if (!q->on || q->item != gobj) {
        return true;   /* taken away */
    }
    hurts(gobj, q);
    if (q->refresh > 0 && --q->refresh == 0) {
        hits_again(gobj);
    }
    return false;
}

static void item_phys(HSD_GObj* gobj)
{
    Item* ip = GET_ITEM(gobj);
    const HzPiece* q = &hz_piece[vars(ip)->slot];
    ip->pos.x = q->x + q->dx + item_x(q);   /* whoever is hit flies away from here */
    ip->pos.y = q->y + q->dy;
    ip->pos.z = 0.0F;
    ip->x40_vel.x = ip->x40_vel.y = ip->x40_vel.z = 0.0F;
}

static bool item_met(HSD_GObj* gobj)   /* it hit someone, or their shield */
{
    Item* ip = GET_ITEM(gobj);
    HzPiece* q = &hz_piece[vars(ip)->slot];
    q->refresh = q->kind == HZ_BILL ? 60 : hz_kind[q->kind].hit[0].element == HitElement_Nap ? 240 : 45;   /* whoever sleeps must get to wake up */
    if (q->kind == HZ_TOOLS) {
        q->spent = 1;   /* gone at its first hit */
    }
    return false;
}

static ItemStateTable item_states[] = { { -1, item_anim, item_phys, no } };
static ItemLogicTable item_logic = {
    .states = item_states,
    .spawned = nothing,
    .destroyed = nothing,
    .dmg_dealt = item_met,
    .dmg_received = no,
    .reflected = no,
    .shield_bounced = no,
    .hit_shield = item_met,
};

int mu_hazard_item(struct Item* ip)
{
    if (!mu_hazard_now() || ip->kind != It_Kind_Old_Kuri) {
        return 0;
    }
    ip->xC4_article_data = &article;
    ip->xB8_itemLogicTable = &item_logic;
    return 1;
}

static void item_make(int slot)
{
    HzPiece* q = &hz_piece[slot];
    const Article* own = DP(it_804D6D38[It_PKind_Random - It_Kind_Kuriboh]);   /* the stages' own hurting parts': always there */
    SpawnItem spawn;
    Item* ip;
    int h;
    article = *own;
    memset(&attr, 0, sizeof attr);
    attr.x0_78 = 6;
    attr.x0_hold_kind = 1;
    attr.x1_5 = 1;
    attr.x40.top = attr.x40.bottom = attr.x40.right = attr.x40.left = 2.0F;
    attr.x60_scale = 1.0F;
    attr.destroy_gfx = -1;
    attr.x68 = -1;
    attr.x6C = attr.x70 = attr.x74 = attr.x7C = attr.x80 = 0x00083D60;
    attr.destroy_sfx = 0x00083D60;
    DISC_SET(article.x0_common_attr, &attr);
    memset(&spawn, 0, sizeof spawn);
    spawn.kind = It_Kind_Old_Kuri;
    spawn.hold_kind = 8;
    spawn.pos.x = spawn.prev_pos.x = q->x + item_x(q);
    spawn.pos.y = spawn.prev_pos.y = q->y;
    spawn.facing_dir = 1.0F;
    spawn.x44_flag.b0 = 1;
    spawn.x48_ground_or_air = GA_Air;
    q->item = mu_volley_item_create(&spawn);
    if (q->item == NULL) {
        return;
    }
    ip = GET_ITEM(q->item);
    vars(ip)->slot = slot;
    vars(ip)->set = -1;
    ip->kind = ITEM_KIND;
    for (h = 0; h < 4; h++) {   /* a new item has what the memory held before: hit_on doesn't set every field */
        memset(&ip->x5D4_hitboxes[h].hit, 0, sizeof ip->x5D4_hitboxes[h].hit);
    }
    HSD_GObjGXLink_8039084C(q->item);   /* the piece's picture is drawn elsewhere */
    Item_80268E5C(q->item, 0, ITEM_ANIM_UPDATE);
    ip->xAC8_hurtboxNum = 0;            /* nobody hits it */
    ip->xDCC_flag.b4567 = 0;            /* a turned still's item may be past the blast line: it stays */
    it_802725D4(q->item);
}

/* The game's own items, at Go. */
static void trap_make(HzPiece* q)
{
    const f32 foot = q->y - hz_kind[q->kind].h * 0.5F;
    SpawnItem spawn;
    HSD_GObj* gobj;
    q->spent = 1;
    memset(&spawn, 0, sizeof spawn);
    spawn.kind = q->kind == HZ_MINE ? It_Kind_MSBomb : q->kind == HZ_BOBOMB ? It_Kind_BombHei : q->kind == HZ_BUMPER ? It_Kind_Flipper : It_Kind_Freeze;
    spawn.pos.x = q->x;
    spawn.pos.y = q->kind == HZ_BUMPER ? q->y : foot + (q->kind == HZ_MINE ? 3.0F : 1.0F);
    spawn.prev_pos = spawn.pos;
    spawn.facing_dir = (f32) q->dir;
    spawn.x44_flag.b0 = q->kind != HZ_BUMPER;
    gobj = Item_80268B18(&spawn);
    if (gobj == NULL) {
        return;
    }
    if (q->kind == HZ_MINE) {
        itMSBomb_Logic19_Thrown(gobj);      /* it sticks to the floor, and is armed a while after */
    } else if (q->kind == HZ_BOBOMB) {
        it_8027F8E0(gobj);                  /* as it_8027D670 */
    } else if (q->kind == HZ_BUMPER) {      /* as a stage's (itFlipper_Spawn), but with no part of a stage to hang on */
        GET_ITEM(gobj)->xDD4_itemVar.flipper.xDE8_isStageFixed = 1;
        itFlipper_Settle(gobj);
    }
}

/* ---- what shocks ---- */

/* gr/ground.c Ground_801C5700, for the line someone touches: 1 when it is a piece's; *hit: what it does to them. */
int mu_hazard_touch(int line, void** hit)
{
#define SIDE(angle, damage, growth, fixed, base, element, sound) { HitCapsule_Enabled, damage, angle, growth, fixed, base, element, 1, sound }
#define SIDES(d, g, f, b, e, s) { SIDE(90, d, g, f, b, e, s), SIDE(0, d, g, f, b, e, s), SIDE(270, d, g, f, b, e, s), SIDE(180, d, g, f, b, e, s) }
    /* on it, right of it, under it, left of it */
    static lbColl_80008D30_arg1 shock[4] = SIDES(10, 100, 150, 0, HitElement_Electric, 7);   /* GrTFx.dat's and GrTFc.dat's */
    static lbColl_80008D30_arg1 spikes[4] = SIDES(20, 100, 0, 70, HitElement_Slash, 3);      /* GrNPo.dat's 25 and 120 killed at 0% (the user, 2026-12-27) */
    static lbColl_80008D30_arg1 fire[4] = SIDES(12, 80, 0, 45, HitElement_Fire, 5);          /* these four: the first version's damage and growth */
    static lbColl_80008D30_arg1 light[4] = SIDES(6, 70, 0, 30, HitElement_Fire, 5);
    static lbColl_80008D30_arg1 flame[4] = SIDES(15, 80, 0, 50, HitElement_Fire, 5);
    static lbColl_80008D30_arg1 neon[4] = SIDES(8, 40, 0, 30, HitElement_Electric, 7);
    static lbColl_80008D30_arg1 race = { HitCapsule_Enabled, 30, 361, 100, 0, 120, HitElement_Electric, 1, 7 };
    const int at = line - line0;
    const HzPiece* q;
    if (!mu_hazard_now() || line0 < 0 || at < 0 || at >= HZ_SLOTS * 4) {
        return 0;
    }
    q = &hz_piece[at / 4];
    *hit = NULL;
    if (q->on && hz_live > 0) {
        const int kind = mpLineGetKind(line);   /* as grTFalco_80220ACC: a turned one's sides are what the game takes them for */
        const int side = kind == CollLine_Floor ? 0 : kind == CollLine_RightWall ? 1 : kind == CollLine_Ceiling ? 2 : 3;
        switch (q->kind) {
        case HZ_SHOCK:
        case HZ_SQUARE: *hit = &shock[side]; break;
        case HZ_RACE: *hit = &race; break;
        case HZ_SPIKES: *hit = &spikes[side]; break;
        case HZ_FIRE: *hit = &fire[side]; break;
        case HZ_LIGHT: *hit = &light[side]; break;
        case HZ_FLAME: *hit = &flame[side]; break;
        case HZ_NEON: *hit = &neon[side]; break;
        }
    }
    return 1;
}

/* ---- the barrels ---- */

static HSD_GObj* barrels;   /* what the game's barrel code knows them by */

static int is_barrel(const HzPiece* q)
{
    return q->on && (q->kind == HZ_BARREL || q->kind == HZ_N64);
}

static void barrel_stay(Fighter_GObj* gobj)
{
    int i;
    for (i = 0; i < HZ_SLOTS; i++) {
        const HzPiece* q = &hz_piece[i];
        if (is_barrel(q) && q->rider == gobj) {
            Fighter* fp = GET_FIGHTER(gobj);
            fp->cur_pos.x = q->x + q->dx;
            fp->cur_pos.y = q->y + q->dy - 4.0F;
        }
    }
}

static bool barrel_takes(Ground_GObj* ground, Fighter_GObj* gobj)
{
    Vec3 at;
    int i;
    if (hz_live <= 0) {
        return false;
    }
    ftLib_80086644(gobj, &at);
    for (i = 0; i < HZ_SLOTS; i++) {
        HzPiece* q = &hz_piece[i];
        const f32 x = q->x + q->dx, y = q->y + q->dy, dx = at.x - x, dy = at.y - y;
        if (is_barrel(q) && q->rider == NULL && q->hold == 0 && dx * dx + dy * dy < BARREL_REACH * BARREL_REACH) {
            Vec3 in;
            q->rider = gobj;
            q->hold = 1;
            q->fire = 0;
            in.x = x;
            in.y = y - 4.0F;
            in.z = 0.0F;
            Ground_801C4D70(ground, &in, 0.0F);
            lbAudioAx_800237A8(SFX_BARREL_IN, 0x7F, pan(q));
            efSync_Spawn(0x405, NULL, &at);
            ftLib_80086C18(gobj, 0xD, 0x1E);
            return true;
        }
    }
    return false;
}

static void barrel_step(HzPiece* q)
{
    Fighter* fp;
    if (q->rider == NULL) {
        q->hold += q->hold < 0;
        return;
    }
    fp = GET_FIGHTER(q->rider);
    if (fp->motion_id != ftCo_MS_BarrelWait) {   /* taken out some other way */
        q->rider = NULL;
        q->hold = -20;
        return;
    }
    fp->accessory1_cb = barrel_stay;
    q->hold++;
    if (q->fire == 0 && (q->hold > BARREL_HOLD || (q->hold > 2 && fp->input.pressed_buttons & HSD_PAD_AB))) {
        q->fire = q->kind == HZ_N64 ? 12 : 1;    /* Kongo Jungle's fires at once, the older one draws itself together first */
    }
    if (q->fire > 0 && --q->fire == 0) {
        static const lbColl_80008D30_arg1 shot = { HitCapsule_Enabled, 0, 361, 0, 0, 180 };
        lbColl_80008D30_arg1 hit = shot;
        HSD_GObj* gobj = q->rider;
        const f32 turn = q->kind == HZ_N64 ? q->tip * 57.29578F : (f32) q->turn;
        Vec3 at;
        q->rider = NULL;
        q->hold = -30;
        at.x = q->x + q->dx;
        at.y = q->y + q->dy - 4.0F;
        at.z = 0.0F;
        ftCo_8009EC70(gobj, &at, &hit, fmodf(turn + 90.0F + 720.0F, 360.0F));
        lbAudioAx_800237A8(SFX_BARREL_OUT, 0x7F, pan(q));
        at.y += 4.0F;
        efSync_Spawn(0x405, NULL, &at);
    }
}

/* Kongo Jungle N64's: to and fro, and every few seconds once round, to stop somewhere else: mostly straight up. */
static void n64_step(HzPiece* q, int slot)
{
    static const u8 often[8] = { 50, 10, 1, 1, 1, 1, 1, 10 };   /* of its eight directions, from up round to the left */
    if (q->v > 0.0F) {   /* v: how far; t: where on its way, a whole turn of it 498 frames as there */
        const f32 whole = 498.0F * q->v / N64_WAY, at = fmodf((f32) (hz_live - 1) + whole * 0.25F, whole) / whole * 2.0F;
        const f32 u = at < 1.0F ? at : 2.0F - at;
        q->dx = q->v * (2.0F * u * u * (3.0F - 2.0F * u) - 1.0F);
    }
    if (q->t > 0) {
        q->t--;
    } else if (q->way == 0) {   /* t: until it turns; then until it has turned: 4 degrees a frame */
        int k = 0, d = (int) hz_chance(slot, 75);
        while (d >= often[k]) {
            d -= often[k++];
        }
        d = (k * 45 - (int) floorf(q->tip * 57.29578F + 0.5F)) % 360;
        d = (d + 360) % 360 + 360;
        q->way = (s16) (d / 4 + (d % 4 != 0));
        q->spent = (s16) d;
    } else {
        const int by = q->spent < 4 ? q->spent : 4;
        q->tip += (f32) by * 0.017453292F;
        q->spent = (s16) (q->spent - by);
        if (--q->way == 0) {
            q->t = (s16) (180 + (int) hz_chance(slot, 180));
        }
    }
}

/* ---- each frame ---- */

static f32 edge(int side)   /* the blast lines */
{
    return side == 0 ? Stage_GetBlastZoneLeftOffset() : side == 1 ? Stage_GetBlastZoneRightOffset() : Stage_GetBlastZoneBottomOffset();
}

static void bill_step(HzPiece* q, int slot)
{
    const f32 a = (f32) q->turn * 0.017453292F, x = sinf(a), y = -cosf(a), nose = hz_kind[HZ_BILL].h * 0.5F;
    q->t++;
    switch (q->way) {
    case BILL_WAIT:
        if (q->t > 60) {
            q->way = BILL_FLY;
            q->t = 0;
            lbAudioAx_800237A8(0x73, 0x7F, pan(q));
        }
        break;
    case BILL_FLY: {
        const f32 at_x = q->x + q->dx, at_y = q->y + q->dy, v = 0.513F;
        if (in_way(at_x, at_y, at_x + x * (nose + v), at_y + y * (nose + v), slot)) {
            q->way = BILL_DRILL;
            q->t = 0;
        } else {
            q->dx += x * v;
            q->dy += y * v;
            if (at_x < edge(0) - 30.0F || at_x > edge(1) + 30.0F || at_y < edge(2) - 30.0F || at_y > Stage_GetBlastZoneTopOffset() + 30.0F) {
                q->way = BILL_GONE;
                q->t = 0;
            }
        }
        break;
    }
    case BILL_DRILL:
        q->dx += x * 0.058F;
        q->dy += y * 0.058F;
        if (q->t >= 180) {
            q->way = BILL_FLASH;
            q->t = 0;
        }
        break;
    case BILL_FLASH:
        if (q->t >= 60) {
            q->way = BILL_BLAST;
            q->t = 0;
            lbAudioAx_800237A8(SFX_BOOM, 0x7F, pan(q));
        }
        break;
    case BILL_BLAST:
        if (q->t >= 100) {
            q->way = BILL_GONE;
            q->t = 0;
        }
        break;
    default:
        q->dx = q->dy = 0.0F;
        if (q->t >= 120) {
            q->way = BILL_WAIT;
            q->t = 0;
        }
        break;
    }
}

/* Flat Zone's: screwdriver, hammer, pliers, bucket, wrench (GrFz.dat's item 230). way: the one that falls, 0 while it waits. */
static void tools_step(HzPiece* q, int slot)
{
    static const f32 start[5] = { 1.1F, 1.2F, 1.3F, 1.4F, 1.5F }, turn[5] = { 10.0F, 21.0F, 8.0F, 22.0F, 12.0F };
    q->t++;
    if (q->way == 0) {
        if (q->t >= 60) {
            q->way = (s16) (1 + q->fire);
            q->t = q->spent = 0;
            q->v = start[q->fire];
        }
        return;
    }
    q->tip += turn[q->fire] * 0.017453292F;
    if (q->spent || in_way(q->x, q->y + q->dy, q->x, q->y + q->dy - q->v - 1.5F, slot) || q->y + q->dy < edge(2) - 20.0F) {
        q->way = 0;
        q->t = q->spent = 0;
        q->fire = (s16) hz_chance(slot, 5);   /* the next one */
        q->dy = q->tip = 0.0F;
        return;
    }
    q->dy -= q->v;
    q->v = q->v + 0.02F > start[q->fire] + 0.4F ? start[q->fire] + 0.4F : q->v + 0.02F;
}

static void gone(HzPiece* q, int slot, int on)
{
    if (q->away != on) {
        q->away = (u8) on;
        if (!on) {
            q->back = 1;
        }
        lines_show(slot, !on);
    }
}

static int room_again(const HzPiece* q, const Who* who, int n, f32 by)   /* nobody stands where it comes back */
{
    return !near_to(who, n, q->x, q->y, hz_kind[q->kind].w * 0.5F + by, hz_kind[q->kind].h * 0.5F + by);
}

/* Rainbow Cruise's first carpet's way, from where it starts (GrRc.dat, map 4 joint 1's spline): an even step each. */
static const f32 carpet_way[12][2] = { { 0.0F, 0.0F },     { 16.2F, 27.3F },   { 35.9F, 52.2F },   { 59.2F, 73.9F },
                                       { 85.3F, 90.9F },   { 114.4F, 103.5F }, { 144.9F, 110.4F }, { 176.5F, 110.6F },
                                       { 207.5F, 104.3F }, { 236.7F, 92.5F },  { 264.1F, 75.8F },  { 288.8F, 57.1F } };

static void carpet_step(HzPiece* q, int slot)
{
    const f32 step = 347.66F / 11.0F;
    int at;
    f32 u;
    if (q->ridden < 3 && hz_live > 1) {
        q->v += q->v < 347.0F ? 0.316F : 0.0F;
    } else if (q->v > 0.0F && q->ridden > 200) {   /* left behind: back where it began */
        q->v = 0.0F;
        q->dx = q->dy = 0.0F;
        q->back = 1;
        lines_move(slot, 1);
        return;
    }
    at = (int) (q->v / step);
    at = at > 10 ? 10 : at;
    u = q->v / step - (f32) at;
    q->dx = (carpet_way[at][0] + (carpet_way[at + 1][0] - carpet_way[at][0]) * u) * (f32) q->dir;
    q->dy = carpet_way[at][1] + (carpet_way[at + 1][1] - carpet_way[at][1]) * u;
}

static void tilt_step(HzPiece* q, int slot, const Load* l)
{
    const f32 deg = 0.017453292F, flat = 6.2831853F;
    f32 off;
    if (l->any) {
        const f32 by = l->turn * 0.3F;
        q->tip += (by > 3.0F ? 3.0F : by < -3.0F ? -3.0F : by) * deg;
    } else {
        q->tip += q->tip > 0.5F * deg ? -0.5F * deg : q->tip < -0.5F * deg ? 0.5F * deg : -q->tip;
    }
    off = fmodf(q->tip + flat * 4.0F, flat);
    gone(q, slot, off > 1.1F && off < flat - 1.1F);   /* too steep to stand on */
    q->back = 0;
}

static void cloud_step(HzPiece* q, int slot)
{
    const int on = q->ridden < 3 && hz_live > 1;
    switch (q->way) {
    case 0:
        q->dy += on ? -0.15F : 0.15F;
        q->dy = q->dy < -6.0F ? -6.0F : q->dy > 0.0F ? 0.0F : q->dy;
        q->t = (s16) (on ? q->t + 1 : 0);
        if (q->t >= 120) {
            q->way = 1;
            q->t = 0;
        }
        break;
    case 1:
        if (++q->t == 30) {
            gone(q, slot, 1);
        }
        if (q->t >= 99) {
            q->way = 2;
            q->t = 0;
        }
        break;
    case 2:
        if (++q->t >= 182) {
            q->way = 3;
            q->t = 0;
            q->dy = 0.0F;
        }
        break;
    default:
        if (++q->t >= 100) {
            q->way = 0;
            q->t = 0;
            gone(q, slot, 0);
        }
        break;
    }
}

static void pulley_step(HzPiece* q, int slot, const Load* l)
{
    if (q->way == 0) {   /* tip: how fast; dy: the left side up, the right one down */
        if (l->any) {
            q->tip = (q->tip + (l->right - l->left) * 0.001F) * 0.93F;
            q->tip = q->tip > 1.2F ? 1.2F : q->tip < -1.2F ? -1.2F : q->tip;
            q->dy += q->tip;
        } else {
            q->tip = 0.0F;
            q->dy += q->dy > 0.22F ? -0.22F : q->dy < -0.22F ? 0.22F : -q->dy;
        }
        if (fabsf(q->dy) > 34.0F) {   /* the rope gives way */
            q->way = 1;
            q->t = 0;
            q->v = q->tip = 0.0F;
            lbAudioAx_800237A8(SFX_BREAK, 0x7F, pan(q));
        }
        return;
    }
    q->t++;
    if (q->t < 120) {
        q->tip += 0.04F;
        q->v += q->tip;
    } else if (q->t == 120) {
        gone(q, slot, 1);
    } else if (q->t >= 600) {
        q->way = 0;
        q->v = q->dy = q->tip = 0.0F;
        gone(q, slot, 0);
    }
}

static void donut_step(HzPiece* q, int slot)
{
    switch (q->way) {
    case DONUT_STILL:
        q->t = (s16) (q->ridden < 3 && hz_live > 1 ? q->t + 1 : 0);
        if (q->t > 30) {
            q->way = DONUT_SHAKE;
            q->t = 0;
        }
        break;
    case DONUT_SHAKE:
        if (++q->t >= 60) {
            q->way = DONUT_FALL;
            q->t = 0;
            q->v = 0.0F;
        }
        break;
    case DONUT_FALL:
        q->v = q->v + 0.0198F > 1.32F ? 1.32F : q->v + 0.0198F;
        q->dy -= q->v;
        if (q->y + q->dy < edge(2) - 10.0F) {
            q->way = DONUT_GONE;
            q->t = 0;
            gone(q, slot, 1);
        }
        break;
    default:
        if (++q->t >= 60) {
            q->way = DONUT_STILL;
            q->t = 0;
            q->dy = 0.0F;
            gone(q, slot, 0);
        }
        break;
    }
}

static void step(int slot, const Who* who, int n)
{
    HzPiece* q = &hz_piece[slot];
    const HzKind* k = &hz_kind[q->kind];
    Load load;
    memset(&load, 0, sizeof load);
    if (q->line >= 0 && !q->spent) {   /* its floor is gone: not there either */
        q->away = (u8) !stand(q);
        if (q->away) {
            return;
        }
    }
    if (k->solid != HZP_NONE && line0 >= 0) {
        load = ridden(slot, who, n);
    }
    if (q->back > 0 && ++q->back > (q->kind == HZ_BRICK || q->kind == HZ_BOMB ? 30 : 120)) {
        q->back = 0;
    }
    switch (q->kind) {
    case HZ_KLAP: {
        const int f = hz_klap_frame();
        if (f >= 0) {
            int at = (f - KLAP_FROM) / 4;
            const f32 u = (f32) ((f - KLAP_FROM) % 4) * 0.25F;
            at = at > 18 ? 18 : at;
            q->dx = (klap_way[at][0] + (klap_way[at + 1][0] - klap_way[at][0]) * u) * (f32) q->dir;
            q->dy = klap_way[at][1] + (klap_way[at + 1][1] - klap_way[at][1]) * u;
        }
        break;
    }
    case HZ_BILL:
        bill_step(q, slot);
        break;
    case HZ_TOOLS:
        tools_step(q, slot);
        break;
    case HZ_N64:
        n64_step(q, slot);
        barrel_step(q);
        break;
    case HZ_BARREL:
        barrel_step(q);
        break;
    case HZ_CARPET:
        carpet_step(q, slot);
        break;
    case HZ_TILT:
        tilt_step(q, slot, &load);
        break;
    case HZ_CLOUD:
        cloud_step(q, slot);
        break;
    case HZ_PULLEY:
        pulley_step(q, slot, &load);
        break;
    case HZ_DONUT:
        donut_step(q, slot);
        break;
    case HZ_BRICK:
    case HZ_SPIN:
    case HZ_BOMB:
        q->spent += q->spent > 0 && q->spent < 999;
        if (q->t > 0) {
            if (--q->t <= 0) {
                if (room_again(q, who, n, q->kind == HZ_BRICK ? 10.0F : 5.0F)) {
                    gone(q, slot, 0);
                    q->spent = 0;
                } else {
                    q->t = 1;   /* someone is in it */
                }
            }
        } else if (block_hit(slot, who, n, q->kind != HZ_BOMB)) {
            q->t = q->kind == HZ_BRICK ? BRICK_AWAY : q->kind == HZ_SPIN ? SPIN_AWAY : BOMB_AWAY;
            gone(q, slot, 1);
            if (q->kind == HZ_BRICK) {
                effect(0x442, q->x, q->y);   /* Mushroom Kingdom's (gr/grinishie1.c) */
            } else if (q->kind == HZ_BOMB) {
                q->spent = 1;
                effect(0x40F, q->x, q->y);   /* Green Greens' (gr/grgreens.c) */
            }
            lbAudioAx_800237A8(q->kind == HZ_BRICK ? SFX_BREAK : q->kind == HZ_BOMB ? SFX_BOOM : 0x71, 0x7F, pan(q));
        }
        break;
    case HZ_MINE:
    case HZ_BOBOMB:
    case HZ_BUMPER:
    case HZ_FREEZE:
        if (!q->spent) {
            trap_make(q);
        }
        break;
    default:
        break;
    }
    if (k->solid != HZP_NONE && line0 >= 0 && !q->away) {
        lines_move(slot, 0);
    }
}

void hz_live_step(void)
{
    Who who[HZ_PLAYERS * 2];
    const int n = everyone(who), kind = stage_info.grkind;
    int i;
    hz_live++;
    for (i = 0; i < n; i++) {   /* until a barrel takes them again: only the stages with one count it (ftCo_800C0A98) */
        if (who[i].fp->bury_timer_2 > 0 && kind != Gr_Kind_OldKongo && kind != Gr_Kind_Kongo && kind != Gr_Kind_ShrineRoute &&
            kind != Gr_Kind_Pushon && kind != Gr_Kind_Zebes)
        {
            who[i].fp->bury_timer_2--;
        }
    }
    for (i = 0; i < HZ_SLOTS; i++) {
        if (hz_piece[i].on) {
            step(i, who, n);
        }
    }
}

/* ---- the stage is new ---- */

static void fresh(HzPiece* q)   /* as it was put down */
{
    q->dx = q->dy = q->tip = q->v = 0.0F;
    q->way = q->t = q->spent = q->refresh = q->hold = q->fire = q->back = 0;
    q->ridden = 9999;
    q->away = 0;
    q->rider = NULL;
    q->item = NULL;
}

static void lines_again(void)   /* the pieces one stands on */
{
    int i;
    for (i = 0; i < HZ_SLOTS && line0 >= 0; i++) {
        lines_wire(i);
        lines_show(i, hz_piece[i].on && hz_kind[hz_piece[i].kind].solid != HZP_NONE);
    }
}

/* mu_tennis.c: the stage has been set up, for the match's first point or again. */
void hz_stage_again(void)
{
    int i;
    hz_live = 0;
    for (i = 0; i < HZ_SLOTS; i++) {
        if (hz_piece[i].on) {
            fresh(&hz_piece[i]);
        }
    }
    lines_again();
    barrels = GObj_Create(3, 5, 0);
    ftCo_800C0764(barrels, 2, barrel_takes);
    hz_look_make();
}

static f32 n64_room(const HzPiece* q)   /* how far it can go to both sides without going into the stage */
{
    f32 far;
    for (far = 4.0F; far <= N64_WAY; far += 4.0F) {
        int side;
        for (side = -1; side <= 1; side += 2) {
            const f32 x = q->x + far * (f32) side;
            f32 at[HZ_SHAPE][2];
            hz_shape(HZ_N64, 1, 0, x, q->y, at);
            if (x < edge(0) || x > edge(1) || hz_stage_in_way((const f32 (*)[2]) at, 0) != NULL) {
                return far < 8.0F ? 0.0F : far - 4.0F;
            }
        }
    }
    return N64_WAY;
}

/* The next point's Ready: everything that has been put down is there. */
void hz_live_start(void)
{
    int i;
    hz_live = 0;
    for (i = 0; i < HZ_SLOTS; i++) {
        if (hz_piece[i].on) {
            fresh(&hz_piece[i]);
        }
    }
    lines_again();
    for (i = 0; i < HZ_SLOTS; i++) {
        HzPiece* q = &hz_piece[i];
        const HzKind* k = &hz_kind[q->kind];
        if (!q->on) {
            continue;
        }
        if (k->flags & HZF_FLOOR && (q->line < 0 || !stand(q))) {   /* what it stood on is gone: down to the next floor */
            f32 top;
            q->line = (s16) hz_floor_under(q->x, q->y, &top);
            if (q->line < 0) {
                q->on = 0;
                continue;
            }
            hz_floor_keep(q);
            stand(q);
        }
        if (q->kind == HZ_N64) {
            q->v = n64_room(q);
            q->tip = (f32) q->turn * 0.017453292F;
            q->t = (s16) (180 + (int) hz_chance(i, 180));
        }
        if (q->kind == HZ_TOOLS) {
            q->fire = (s16) hz_chance(i, 5);
        }
        if (q->kind == HZ_OIL) {
            Vec3 at;
            at.x = q->x;
            at.y = q->y - k->h * 0.5F;
            at.z = 0.0F;
            grDynamicAttr_801CA0F8(0x11, &at, q->line, 22.0F, 0);
        }
        if (k->hits > 0) {
            item_make(i);
        }
    }
}
