/* Volleyball Mode's ball (mu_volley.c): Akaneia's stage item. A hit sends it off as a fighter would fly, with its own
 * gravity and top speed; it bounces off the walls, the ceiling and the net, whose top rolls it to one side, and lands
 * where it meets the floor. Every hit adds to its damage, which wears off again; its colour and its trail follow it.
 *
 * The order of the float operations is Akaneia's. From Melee Unlocked 1.0.95's reading of the item's code
 * (GPL-2.0-or-later). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <melee/cm/camera.h>
#include <melee/ft/fighter.h>
#include <melee/ft/types.h>
#include <melee/gm/gmvs.h>
#include <melee/gr/ground.h>
#include <melee/it/inlines.h>
#include <melee/it/itdraw.h>
#include <melee/it/itgroundcoll.h>
#include <melee/it/item.h>
#include <melee/it/itmaplib.h>
#include <melee/it/it_26B1.h>
#include <melee/it/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/lb/lbvector.h>
#include <mu_native.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include "mu_volley.h"

#define GRAVITY 0x1.a1cac0p-5F        /* 0.051 */
#define FALL_MAX 0x1.266666p+1F       /* 2.3 */
#define FRICTION 0x1.4e3bcep-8F       /* 0.0051 */
#define LAND_SPEED -0x1.051eb8p-1F    /* -0.51: falling slower than this it stays down */
#define SPIN 0x1.99999ap-4F           /* 0.1 */
#define BALL_SIZE 6.5F
#define HOT 100                       /* the damage past the least at which the colours end */
#define DECAY_EVERY 10                /* frames for one of damage */
#define BARRIER_JOINT 2               /* the wall over the net: for fighters, not for the ball */
#define TRAIL 15
#define TRAIL_WIDTH 3.0F
#define BALL_KIND 0xD2                /* what the ball calls itself once made */
#define BALL_ARTICLE 5000             /* and in the court's file */
#define DEG 0x1.1df4722d4405fp-6
#define PI2 0x1.921fb54442d18p+2
#define PI1 0x1.921fb54442d18p+1

typedef struct BallVars {
    Vec3 last_pos;
    Vec3 vel;         /* the hit's */
    Vec3 vel2;        /* gravity's and friction's */
    s32 frames;
    s32 hits;         /* touches in a row by one side */
    s32 side;         /* whose; -1 none */
    s32 attack;       /* the last touch's attack: one attack touches once */
    u8 landed, net_hit, trail_on, trail_n;
    struct { f32 x, y, angle; } trail[TRAIL];
} BallVars;
_Static_assert(sizeof(BallVars) <= sizeof(((Item*) 0)->xDD4_itemVar), "the ball fits the item's variables");

/* The net's boxes, in the stage's units: its post, and the floor under it. */
typedef struct Box {
    f32 x, y, w, h;
    int floor;
    f32 slope;        /* of its top */
} Box;
static const Box ball_net[2] = {
    { -0.5F, 0.0F, 1.0F, 22.5F, 0, 0x1.a3ff08p-2F },
    { -1.0F, -1.0F, 2.0F, 1.0F, 1, 0.0F },
};
enum { LEFT = 0x80, RIGHT = 0x40, TOP = 0x20, BOTTOM = 0x10 };

static Article* ball_article;

static BallVars* vars(HSD_GObj* ball)
{
    return (BallVars*) &GET_ITEM(ball)->xDD4_itemVar;
}

/* ---- the trail ---- */

static void ball_trail_step(HSD_GObj* ball)
{
    const Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    f32 a = v->trail[0].angle;
    memmove(&v->trail[1], &v->trail[0], sizeof v->trail[0] * (TRAIL - 1));
    if (v->trail_n < TRAIL) {
        v->trail_n++;
    }
    if (ip->x40_vel.x != 0.0F || ip->x40_vel.y != 0.0F) {
        a = atan2f(ip->x40_vel.y, ip->x40_vel.x);
        if (a < 0.0F) {
            a = (f32) ((f64) a + PI2);
        }
    }
    v->trail[0].x = ip->pos.x;
    v->trail[0].y = ip->pos.y;
    v->trail[0].angle = a;
}

static u8 mix(u8 a, u8 b, f32 t)
{
    return (u8) (s32) ((f32) a * (1.0F - t) + (f32) b * t);
}

static GXColor ball_heat(const Item* ip)   /* light blue, pink, red */
{
    static const GXColor heat[3] = { { 0x28, 0xFF, 0xFF, 0xFF }, { 0xFF, 0x7D, 0xFF, 0xFF }, { 0xFF, 0x63, 0x63, 0xFF } };
    const f32 top = (f32) (VLY_DMG_MIN + HOT);
    f32 d = (f32) ip->xC9C;
    const GXColor* c = heat;
    GXColor out;
    d = ((d > top ? top : d) - (f32) VLY_DMG_MIN) / top;
    if (d < 0.0F) {
        d = 0.0F;
    }
    if (d < 0.5F) {
        d = d / 0.5F;
    } else {
        d = (d - 0.5F) / 0.5F;
        c++;
    }
    out.r = mix(c[0].r, c[1].r, d);
    out.g = mix(c[0].g, c[1].g, d);
    out.b = mix(c[0].b, c[1].b, d);
    out.a = 0xFF;
    return out;
}

static f32 between(f32 p0, f32 p1, f32 p2, f32 p3)   /* the curve through the points, halfway from p1 to p2 */
{
    return (-p0 + 9.0F * p1 + 9.0F * p2 - p3) * 0.0625F;
}

static void ball_trail_pair(f32 x, f32 y, f32 angle, f32 scale, const GXColor* c)
{
    const f32 cs = cosf(angle), sn = sinf(angle), w = scale * TRAIL_WIDTH;
    GXPosition3f32(x + cs - sn * w, y + sn + cs * w, 0.0F);
    GXColor4u8(c->r, c->g, c->b, c->a);
    GXPosition3f32(x + cs + sn * w, y + sn - cs * w, 0.0F);
    GXColor4u8(c->r, c->g, c->b, c->a);
}

static void ball_trail_draw(HSD_GObj* ball)
{
    const Item* ip = GET_ITEM(ball);
    const BallVars* v = vars(ball);
    const int n = v->trail_n;
    GXColor c = ball_heat(ip);
    int i;
    if (!v->trail_on || n < 2 || (ip->x40_vel.x == 0.0F && ip->x40_vel.y == 0.0F)) {
        return;
    }
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_FALSE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    GXSetZCompLoc(GX_FALSE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetCullMode(GX_CULL_NONE);
    GXClearVtxDesc();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXLoadPosMtxImm(HSD_CObjGetViewingMtxPtrDirect(HSD_CObjGetCurrent()), GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16) ((2 * n - 1) * 2));
    for (i = 0; i < n; i++) {
        const f32 fade = 1.0F - (f32) i / (f32) n;
        c.a = (u8) (s32) (fade * 255.0F);
        ball_trail_pair(v->trail[i].x, v->trail[i].y, v->trail[i].angle, fade, &c);
        if (i + 1 < n) {
            const int p = i > 0 ? i - 1 : i, q = i + 2 < n ? i + 2 : i + 1;
            ball_trail_pair(between(v->trail[p].x, v->trail[i].x, v->trail[i + 1].x, v->trail[q].x),
                            between(v->trail[p].y, v->trail[i].y, v->trail[i + 1].y, v->trail[q].y), v->trail[i].angle,
                            fade - 0.5F / (f32) n, &c);
        }
    }
    GXEnd();
    HSD_StateInvalidate(-1);
    HSD_StateInitTev();
    HSD_ClearVtxDesc();
}

static void ball_draw(HSD_GObj* ball, intptr_t pass)
{
    it_8026EECC(ball, pass);
    if (pass == 2) {
        ball_trail_draw(ball);
    }
}

/* ---- hits ---- */

static void ball_fly(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    Item_80268E5C(ball, VLY_WAIT, ITEM_ANIM_UPDATE);
    v->last_pos = ip->pos;
    v->trail_on = 1;
    ip->on_accessory = ball_trail_step;
}

/* Off at the knockback and angle its damage gave it. */
static void ball_launch(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const f32 kb = ip->xCC8_knockback, scale = p_ftCommonData->x100;
    const f32 deg = ip->xCAC_angle == 361 ? 45.0F : (f32) ip->xCAC_angle;
    const f32 rad = (f32) ((f64) deg * DEG);
    f32 c = cosf(rad);
    const f32 s = sinf(rad);
    if (ip->xCCC_incDamageDirection > 0.0F) {
        c = -c;
    }
    v->vel.x = c * kb * scale;
    v->vel.y = kb * s * scale;
    v->vel2.y = 0.0F;
    ball_fly(ball);
    it_802762BC(ip);
}

static void ball_hit_sound(int n)   /* higher with every touch in a row */
{
    vly_sfx(VLY_SFX_HIT + (n < 1 ? 0 : n > 5 ? 4 : n - 1));
}

static bool ball_struck(HSD_GObj* ball)
{
    const Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    /* the fighter, or whose projectile it was */
    HSD_GObj* by = ip->xCEC_fighterGObj != NULL ? ip->xCEC_fighterGObj : ip->xCF0_itemGObj;
    ball_launch(ball);
    if (by != NULL) {
        const Fighter* fp = GET_FIGHTER(by);
        const int side = vly_side_of(fp->player_idx);
        const int attack = fp->x2074.x2088;
        if (side != v->side) {
            v->hits = 1;
            ball_hit_sound(1);
            vly_touched(fp->player_idx);
        } else if (attack != v->attack) {
            v->hits++;
            ball_hit_sound(v->hits);
            vly_touched(fp->player_idx);
        }
        v->attack = attack;
        v->side = side;
    }
    return false;
}

/* ---- movement ---- */

static void ball_bounce_sound(void)
{
    vly_sfx(VLY_SFX_BOUNCE + HSD_Randi(5));
}

static void ball_land(HSD_GObj* ball)
{
    Item_80268E5C(ball, VLY_LAND, ITEM_ANIM_UPDATE);
    it_802762B0(GET_ITEM(ball));
    vars(ball)->trail_on = 0;
}

static void ball_move(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const f32 slow = p_ftCommonData->x204_knockbackFrameDecay;
    f32 vx = v->vel.x, vy = v->vel.y, gx = v->vel2.x, gy = v->vel2.y;
    HSD_JObj* jobj;
    if (ip->msid != VLY_LAND) {
        gy = gy - GRAVITY;
        if (gy < -FALL_MAX) {
            gy = -FALL_MAX;
        }
    }
    if (gx > 0.0F) {
        gx = gx < FRICTION ? 0.0F : gx - FRICTION;
    } else {
        gx = gx > -FRICTION ? 0.0F : gx + FRICTION;
    }
    /* Akaneia compares the squared speed with the step */
    if (!(slow <= (f32) ((f64) vx * (f64) vx + (f64) vy * (f64) vy))) {
        vx = 0.0F;
        vy = 0.0F;
    } else {
        const f32 a = atan2f(vy, vx);
        vx = vx - slow * cosf(a);
        vy = vy - slow * sinf(a);
    }
    ip->x40_vel.x = vx + gx;
    ip->x40_vel.y = vy + gy;
    v->vel.x = vx;
    v->vel.y = vy;
    v->vel2.x = gx;
    v->vel2.y = gy;
    v->last_pos = ip->pos;
    lb_80011E24(GET_JOBJ(ball), &jobj, 1, -1);
    jobj->rotate.y = jobj->rotate.y + ip->x40_vel.x * SPIN;
    jobj->rotate.x = jobj->rotate.x + ip->x40_vel.y * SPIN;
    HSD_JObjSetMtxDirtySub(jobj);
}

/* The way from the last place to this one against a box grown by the ball: where it meets it, and which side. */
static int ball_meets(const Vec3* p0, const Vec3* p1, const Box* b, Vec3* hit, Vec3* normal)
{
    const f32 dx = p1->x - p0->x, dy = p1->y - p0->y;
    f32 x0, x1, y0, y1, near, far, t;
    if (dx == 0.0F && dy == 0.0F) {
        return -1;
    }
    /* standing still along an axis: in the box's range on it all the way, or never */
    if (dx == 0.0F) {
        if (p0->x < b->x || p0->x > b->x + b->w) {
            return -1;
        }
        x0 = -1e30F;
        x1 = 1e30F;
    } else {
        x0 = (b->x - p0->x) * (1.0F / dx);
        x1 = (b->x + b->w - p0->x) * (1.0F / dx);
    }
    if (dy == 0.0F) {
        if (p0->y < b->y || p0->y > b->y + b->h) {
            return -1;
        }
        y0 = -1e30F;
        y1 = 1e30F;
    } else {
        y0 = (b->y - p0->y) * (1.0F / dy);
        y1 = (b->y + b->h - p0->y) * (1.0F / dy);
    }
    if (x0 > x1) {
        t = x0, x0 = x1, x1 = t;
    }
    if (y0 > y1) {
        t = y0, y0 = y1, y1 = t;
    }
    if (x0 > y1 || x1 < y0) {
        return -1;
    }
    near = x0 > y0 ? x0 : y0;
    far = y1 > x1 ? x1 : y1;
    if (near > 1.0F || far < 0.0F) {
        return -1;
    }
    hit->x = dx * near + p0->x;
    hit->y = p0->y + dy * near;
    hit->z = 0.0F;
    if (x0 == y0) {
        return 0;   /* a corner: the last box's side stands */
    }
    normal->x = x0 > y0 ? dx < 0.0F ? 1.0F : -1.0F : 0.0F;
    normal->y = x0 > y0 ? 0.0F : dy < 0.0F ? 1.0F : -1.0F;
    return x0 > y0 ? dx < 0.0F ? RIGHT : LEFT : dy < 0.0F ? TOP : BOTTOM;
}

static f32 within(f32 x, f32 lo, f32 hi)
{
    return x > hi ? hi : x < lo ? lo : x;
}

static void ball_net_meet(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    Vec3 normal = { 0.0F, 0.0F, 0.0F };
    int i;
    for (i = 0; i < 2; i++) {
        const Box* net = &ball_net[i];
        Box b = *net;
        Vec3 hit, vel;
        int side;
        b.x = b.x - BALL_SIZE * 0.5F;
        b.y = b.y - BALL_SIZE * 0.5F;
        b.w = b.w + BALL_SIZE;
        b.h = b.h + BALL_SIZE;
        side = ball_meets(&v->last_pos, &ip->pos, &b, &hit, &normal);
        if (side < 0 || (net->floor && (side & (LEFT | RIGHT)))) {
            continue;
        }
        vel.x = v->vel.x + v->vel2.x;
        vel.y = v->vel.y + v->vel2.y;
        vel.z = 0.0F;
        if ((side & TOP) && net->floor) {
            v->landed = 1;
            if (vel.y > LAND_SPEED) {
                ball_land(ball);
            } else {
                it_802762BC(ip);
            }
        } else if (side & TOP) {
            const f32 mid = b.w * 0.5F + b.x;
            const int left = mid >= hit.x;
            const f32 a = left ? (f32) ((f64) net->slope + PI1) : -net->slope;
            if (vel.y > LAND_SPEED) {   /* slow: it lies on the net and rolls off */
                f32 s = vel.y * sinf(a);
                s = s < 0.0F ? -s : s;
                ip->pos.y = (f32) ((f64) normal.y * 0.01 + (f64) hit.y);
                memset(&v->vel, 0, sizeof v->vel);
                v->vel2.x = left ? vel.x - s : s + vel.x;
                v->vel2.y = 0.0F;
                v->vel2.z = 0.0F;
                v->net_hit |= hit.y >= 12.5F;
                continue;
            }
            /* across the slope of that half */
            normal.x = left ? sinf(a) : -sinf(a);
            normal.y = left ? -cosf(a) : cosf(a);
            normal.z = 0.0F;
            lbVector_Normalize(&normal);
        }
        lbVector_Mirror(&vel, &normal);
        v->vel.x = vel.x * p_ftCommonData->x1BC;
        v->vel.y = vel.y * p_ftCommonData->x1BC;
        v->vel.z = 0.0F;
        v->vel2.x = 0.0F;
        v->vel2.y = 0.0F;
        ball_bounce_sound();
        if (side & (TOP | BOTTOM)) {
            ip->pos.y = (f32) ((f64) normal.y * 0.01 + (f64) hit.y);
            ip->pos.x = within(ip->pos.x, b.x, b.x + b.w);
        } else if (side & (LEFT | RIGHT)) {
            ip->pos.x = (f32) ((f64) normal.x * 0.01 + (f64) hit.x);
            ip->pos.y = within(ip->pos.y, b.y, b.y + b.h);
        }
        v->net_hit |= hit.y >= 12.5F;
    }
}

static void ball_nothing(HSD_GObj* ball)
{
    (void) ball;
}

/* The arena: its floor, ceiling and walls. */
static void ball_arena_meet(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const s32 env = ip->x378_itemColl.env_flags;
    Vec3* normal;
    Vec3 vel;
    if ((env & 0x1FFFF & ~0x1000) == 0) {
        return;
    }
    vel.x = v->vel.x + v->vel2.x;
    vel.y = v->vel.y + v->vel2.y;
    vel.z = 0.0F;
    if (env & 0x18000) {
        v->landed = 1;
        if (vel.y > LAND_SPEED) {
            ball_land(ball);
            return;
        }
        normal = &ip->x378_itemColl.floor.normal;
        it_802762BC(ip);
    } else if (env & 0x6000) {
        normal = &ip->x378_itemColl.ceiling.normal;
    } else if (env & 0xFC0) {
        normal = &ip->x378_itemColl.right_facing_wall.normal;
    } else {
        normal = &ip->x378_itemColl.left_facing_wall.normal;
    }
    lbVector_Mirror(&vel, normal);
    v->vel.x = p_ftCommonData->x1BC * vel.x;
    v->vel.y = p_ftCommonData->x1BC * vel.y;
    v->vel2.x = 0.0F;
    v->vel2.y = 0.0F;
    ball_bounce_sound();
}

/* ---- its states ---- */

static bool ball_no(HSD_GObj* ball)
{
    (void) ball;
    return false;
}

static void ball_stay(HSD_GObj* ball)
{
    vars(ball)->last_pos = GET_ITEM(ball)->pos;
}

static bool ball_spawn_coll(HSD_GObj* ball)
{
    it_8026E15C(ball, ball_nothing);
    return false;
}

/* The damage wears off, and the ball goes from white to red with it. */
static bool ball_fly_anim(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const f32 top = (f32) (VLY_DMG_MIN + HOT);
    HSD_JObj* jobj;
    HSD_Material* mat;
    f32 d;
    if (++v->frames % DECAY_EVERY == 0) {
        ip->xC9C = ip->xC9C - 1 < VLY_DMG_MIN ? VLY_DMG_MIN : ip->xC9C - 1;
    }
    lb_80011E24(GET_JOBJ(ball), &jobj, 1, -1);
    mat = jobj->u.dobj->mobj->mat;
    d = (f32) ip->xC9C;
    d = ((d > top ? top : d) - (f32) VLY_DMG_MIN) / top;
    mat->diffuse.r = 0xFF;
    mat->diffuse.g = mat->diffuse.b = (u8) (s32) (-175.0F * d + 255.0F);
    mat->diffuse.a = 0xFF;
    return false;
}

static bool ball_fly_coll(HSD_GObj* ball)
{
    ball_net_meet(ball);
    it_8026E15C(ball, ball_nothing);
    ball_arena_meet(ball);
    return false;
}

static bool ball_land_coll(HSD_GObj* ball)
{
    it_8026D62C(ball, ball_nothing);
    return false;
}

static ItemStateTable ball_states[] = {
    { 0, ball_no, ball_stay, ball_spawn_coll },
    { 1, ball_fly_anim, ball_move, ball_fly_coll },
    { 1, ball_no, ball_move, ball_fly_coll },
    { 0, ball_no, ball_move, ball_land_coll },
    { 2, ball_no, ball_stay, ball_no },
};

static ItemLogicTable ball_logic = {
    .states = ball_states,
    .spawned = ball_nothing,
    .destroyed = ball_nothing,
    .dmg_received = ball_struck,
};

/* ---- the game's item code ---- */

/* The court's file brings the ball's model and attributes under a number of m-ex's (it/it_26B1.c). */
int mu_volley_article(struct Article* article, int kind)
{
    if (kind != BALL_ARTICLE) {
        return mu_hoops_article(article, kind);
    }
    ball_article = article;
    return 1;
}

/* Made as the game's first stage item, with this data and these states instead (it/item.c). */
int mu_volley_item(Item* ip)
{
    if (!mu_volley_now() || ip->kind != It_Kind_Old_Kuri || ball_article == NULL) {
        return mu_hoops_item(ip);
    }
    ip->xC4_article_data = ball_article;
    ip->xB8_itemLogicTable = &ball_logic;
    return 1;
}

/* ---- for the court ---- */

HSD_GObj* vly_ball_make(int side)
{
    const Vec3 at = vly_serve_point(side);
    SpawnItem spawn;
    HSD_GObj* ball;
    Item* ip;
    BallVars* v;
    CmSubject* cam;
    memset(&spawn, 0, sizeof spawn);
    spawn.kind = It_Kind_Old_Kuri;
    spawn.hold_kind = 8;
    spawn.pos.x = at.x;
    spawn.pos.y = at.y + 10.0F;
    spawn.prev_pos = spawn.pos;
    spawn.facing_dir = 1.0F;
    spawn.x44_flag.b0 = 1;
    spawn.x48_ground_or_air = GA_Air;
    ball = mu_volley_item_create(&spawn);
    ip = GET_ITEM(ball);
    v = vars(ball);
    memset(v, 0, sizeof *v);
    ip->x378_itemColl.joint_id_skip = BARRIER_JOINT;
    Item_80268E5C(ball, VLY_SPAWN, ITEM_ANIM_UPDATE);
    v->side = -1;
    v->attack = -1;
    v->last_pos = ip->pos;
    ip->xC9C = VLY_DMG_MIN;
    ip->kind = BALL_KIND;
    HSD_GObjGXLink_8039084C(ball);
    GObj_SetupGXLink(ball, ball_draw, 6, 0);
    cam = Camera_80029020();
    if (cam != NULL) {
        cam->ext.h.x = cam->target_ext.h.x = -25.0F;
        cam->ext.h.y = cam->target_ext.h.y = 25.0F;
        cam->ext.v.x = cam->target_ext.v.x = 20.0F;
        cam->ext.v.y = cam->target_ext.v.y = 0.0F;
        cam->pos = ip->pos;
        cam->bone_pos = ip->pos;
        ip->x520_cameraBox = cam;
        ip->xDCD_flag.b01 = 1;
    }
    return ball;
}

int vly_ball_served(HSD_GObj* ball)
{
    return GET_ITEM(ball)->msid != VLY_SPAWN;
}

int vly_ball_touches(HSD_GObj* ball, int* side)
{
    *side = vars(ball)->side;
    return vars(ball)->hits;
}

int vly_ball_take_landed(HSD_GObj* ball)
{
    const int was = vars(ball)->landed;
    vars(ball)->landed = 0;
    return was;
}

int vly_ball_take_net_hit(HSD_GObj* ball)
{
    const int was = vars(ball)->net_hit;
    vars(ball)->net_hit = 0;
    return was;
}

/* Gone: hidden, still, not to be hit. */
void vly_ball_explode(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    HSD_JObjSetFlagsAll(GET_JOBJ(ball), JOBJ_HIDDEN);
    ip->xACC_itemHurtbox[0].state = HurtCapsule_Intangible;
    memset(&ip->x40_vel, 0, sizeof ip->x40_vel);
    Item_80268E5C(ball, VLY_GONE, ITEM_ANIM_UPDATE);
    vars(ball)->trail_on = 0;
}

/* The point is over: it bounces on, dark, not to be hit. */
void vly_ball_outplay(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    ColorOverlay* dark = &ip->x548_colorOverlay;
    Item_80268E5C(ball, VLY_OUTPLAY, ITEM_ANIM_UPDATE);
    ip->xACC_itemHurtbox[0].state = HurtCapsule_Intangible;
    dark->x30_color_red = dark->x34_color_green = dark->x38_color_blue = 0.0F;
    dark->x3C_color_alpha = 130.0F;
    dark->x40_colorblend_red = dark->x44_colorblend_green = dark->x48_colorblend_blue = 0.0F;
    dark->x4C_colorblend_alpha = 0.0F;
    dark->x7C_color_enable = 1;
    vars(ball)->trail_on = 0;
}

/* One player: sent back as if hit for 11 to 13, at 30 to 69 degrees. */
void vly_ball_return(HSD_GObj* ball, f32 dir)
{
    Item* ip = GET_ITEM(ball);
    const int dmg = 11 + HSD_Randi(3);
    const int angle = 30 + HSD_Randi(40);
    const int total = ip->xC9C + dmg;
    f64 kb = (f64) (total * dmg) * 0.05 + (f64) total * 0.1;
    kb = kb * (f64) ip->xCC_item_attr->x1C_damage_mul * 1.4 + 18.0;
    ip->xC9C = total;
    ip->xCC8_knockback = (f32) kb;
    ip->xCAC_angle = angle;
    ip->xCCC_incDamageDirection = dir;
    ball_launch(ball);
    vars(ball)->hits = 0;
    vars(ball)->side = -1;
    ball_hit_sound(1);
}
