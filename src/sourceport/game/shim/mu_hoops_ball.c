/* Smashketball's and Soccer's ball (mu_hoops.c): an item as Volleyball Mode's is (mu_volley_ball.c), with Smash Remix's
 * rules for how it flies. Remix's numbers are for its 30 units to one of Melee's: HP() turns them.
 *
 * - A hit adds its damage to the ball's (up to 300) and sends it off at ((p * 0.0669 + p * d * 0.0557) * 1.25 + 26)
 *   * (1 + 0.004 * speed), at most 270. The damage wears off once it is slow, 3.5 seconds after the last hit.
 * - Fast enough (120) it burns: it hurts whom it meets, all but the last to hit it, until it is slow again (50).
 * - It bounces with 0.85 of its speed (0.95 burning), and is shot by the barrels.
 * - Fallen beside the court it comes back up: straight, in the middle of the gap, then over onto the floor. (Remix throws
 *   it up at a slant from the wall. Here it met the floor's side on the way, and fell again.)
 *
 * It meets the court's own lines (the stage file's collision), as a round ball, in steps smaller than itself: Remix's
 * runs through a hoop's edge at full speed; and Melee's own item collision is a diamond, too rough for a ring.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <melee/cm/camera.h>
#include <melee/ef/efsync.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftlib.h>
#include <melee/ft/types.h>
#include <melee/gm/gmvs.h>
#include <melee/gr/ground.h>
#include <melee/gr/stage.h>
#include <melee/gr/types.h>
#include <melee/it/inlines.h>
#include <melee/it/itcoll.h>
#include <melee/it/itdraw.h>
#include <melee/it/item.h>
#include <melee/it/itmaplib.h>
#include <melee/it/it_2725.h>
#include <melee/it/it_26B1.h>
#include <melee/it/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbcollision.h>
#include <melee/mp/types.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include "mu_hoops.h"

#define BALL_ARTICLE 5001
#define BALL_KIND 0xD2            /* what it calls itself once made, as Volleyball Mode's */
#define RADIUS 3.57F              /* courts.py BALL_R */
#define GRAVITY HP(1.65F)
#define FALL_MAX HP(90.0F)        /* no more gravity once it falls this fast */
#define SPEED_MAX HP(270.0F)
#define FIRE_ON HP(120.0F)
#define FIRE_OFF HP(50.0F)
#define GROUND_KEEP 0.96875F
#define GROUND_STOP HP(2.0F)
#define SETTLE HP(5.0F)
#define TOSS HP(30.0F)            /* onto the floor, once it is above it: it lands a third of the way in, under the ring */
#define FLAT 0.97F                /* a line it may lie on: its normal's y */
#define BOUNCE 0.85F
#define BOUNCE_FIRE 0.95F
#define SQUASH_FROM HP(40.0F)
#define REFRESH 16                /* frames before it may hit the same fighter again */
#define SAFE 90                   /* frames nobody can hit it after it appears */
#define PERCENT_STAY 210
#define STEP 1.5F
#define TRAIL 14
#define CAM_AROUND HP(1000.0F)
#define CAM_NEAR 80.0F            /* the ball this far out: the view begins to reach past the backboard or the goal, */
#define CAM_AT 105.0F             /* and from here it reaches this much further, for a television's overscan */
#define CAM_MORE 27.0F
#define DEG 0.017453292F

enum { B_FLY, B_HID };

typedef struct BallVars {
    s16 percent, percent_stay, refresh, safe, cooldown, smoke, barrel_wait;
    s8 hitter, barrel, scored;
    u8 grounded, burns, golden, may_score, squashed, trail_n, rises;
    f32 angle;                    /* its turn */
    f32 trail[TRAIL][2];
} BallVars;
_Static_assert(sizeof(BallVars) <= sizeof(((Item*) 0)->xDD4_itemVar), "the ball fits the item's variables");

static Article* ball_article;

static BallVars* vars(HSD_GObj* ball)
{
    return (BallVars*) &GET_ITEM(ball)->xDD4_itemVar;
}

static f32 speed_of(const Item* ip)
{
    return sqrtf(ip->x40_vel.x * ip->x40_vel.x + ip->x40_vel.y * ip->x40_vel.y);
}

static HSD_JObj* ball_model(HSD_GObj* ball)
{
    return HSD_JObjGetChild(GET_JOBJ(ball));
}

/* ---- the trail: white, or fire ---- */

static void ball_trail_draw(HSD_GObj* ball)
{
    static const GXColor plain = { 0xFF, 0xF4, 0xE0, 0x70 }, fire[2] = { { 0xFF, 0xE0, 0x50, 0xF0 }, { 0xFF, 0x38, 0x08, 0xF0 } },
                         gold = { 0xFF, 0xD0, 0x30, 0xB0 };
    const BallVars* v = vars(ball);
    const int n = v->trail_n;
    int i, layer;
    if (n < 3 || speed_of(GET_ITEM(ball)) < FIRE_OFF * 0.6F) {
        return;
    }
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_FALSE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, v->burns ? GX_BL_ONE : GX_BL_INVSRCALPHA, GX_LO_NOOP);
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
    for (layer = 0; layer <= v->burns; layer++) {   /* fire: a wide red one, a narrow yellow one in it */
        GXColor c = v->burns ? fire[!layer] : v->golden ? gold : plain;
        const u8 full = c.a;
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16) (n * 2));
        for (i = 0; i < n; i++) {
            const int a = i > 0 ? i - 1 : 0, b = i + 1 < n ? i + 1 : i;
            const f32 dx = v->trail[a][0] - v->trail[b][0], dy = v->trail[a][1] - v->trail[b][1];
            const f32 d = sqrtf(dx * dx + dy * dy), fade = 1.0F - (f32) i / (f32) (n - 1);
            const f32 w = d > 0.0F ? RADIUS * (layer ? 0.55F : v->burns ? 1.15F : 0.8F) * fade / d : 0.0F;
            c.a = (u8) (s32) ((f32) full * fade);
            GXPosition3f32(v->trail[i][0] - dy * w, v->trail[i][1] + dx * w, 0.0F);
            GXColor4u8(c.r, c.g, c.b, c.a);
            GXPosition3f32(v->trail[i][0] + dy * w, v->trail[i][1] - dx * w, 0.0F);
            GXColor4u8(c.r, c.g, c.b, c.a);
        }
        GXEnd();
    }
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

/* ---- its look ---- */

static void ball_tint(HSD_GObj* ball)
{
    const BallVars* v = vars(ball);
    HSD_Material* mat = ball_model(ball)->u.dobj->mobj->mat;
    const int heat = v->burns ? (gm_GetFrameCount() & 4 ? 90 : 130) : 255 - v->percent / 3;
    mat->diffuse.r = 0xFF;
    mat->diffuse.g = (u8) (v->golden && !v->burns ? 0xD8 : heat);
    mat->diffuse.b = (u8) (v->golden ? 0x30 : v->burns ? heat / 2 : heat);
    if (v->safe > 0 && v->safe < SAFE - 5 && (v->safe & 4)) {   /* it can't be hit yet: it flashes */
        mat->diffuse.g = mat->diffuse.g / 2;
        mat->diffuse.r = mat->diffuse.b = mat->diffuse.g;
    }
}

static void ball_squash(HSD_GObj* ball, f32 nx, f32 ny)   /* against what it met; until it moves again */
{
    HSD_JObj* jobj = ball_model(ball);
    const int flat = ny * ny > nx * nx;
    jobj->scale.x = flat ? 1.45F : 0.68F;
    jobj->scale.y = flat ? 0.68F : 1.45F;
    jobj->rotate.z = 0.0F;
    jobj->translate.x = -nx * RADIUS * 0.32F;
    jobj->translate.y = -ny * RADIUS * 0.32F;
    HSD_JObjSetMtxDirtySub(jobj);
    vars(ball)->squashed = 1;
}

static void ball_shape(HSD_GObj* ball)
{
    HSD_JObj* jobj = ball_model(ball);
    BallVars* v = vars(ball);
    jobj->scale.x = jobj->scale.y = jobj->scale.z = 1.0F;
    jobj->translate.x = jobj->translate.y = 0.0F;
    v->angle -= GET_ITEM(ball)->x40_vel.x / RADIUS * (v->grounded ? 1.0F : 0.6F);
    v->angle = fmodf(v->angle, 6.2831853F);
    jobj->rotate.z = v->angle;
    HSD_JObjSetMtxDirtySub(jobj);
    v->squashed = 0;
}

/* ---- fire ---- */

static HSD_GObj* ball_hitter_gobj(HSD_GObj* ball)
{
    const int slot = vars(ball)->hitter;
    return slot >= 0 ? Player_GetEntity(slot) : NULL;
}

/* It may hit everyone again but the last to hit it. */
static void ball_hit_again(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    HitCapsule* hit = &ip->x5D4_hitboxes[0].hit;
    HSD_GObj* by = ball_hitter_gobj(ball);
    if (hit->state == HitCapsule_Disabled) {
        return;
    }
    it_8026FCF8(ip, hit);
    if (by != NULL) {
        lbColl_80008688(hit, 0, GET_FIGHTER(by));
    }
}

static void ball_burn(HSD_GObj* ball, int on)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    HitCapsule* hit = &ip->x5D4_hitboxes[0].hit;
    v->burns = (u8) on;
    if (!on) {
        it_802725D4(ball);
        return;
    }
    v->smoke = 0;
    hit->x4 = 0;
    hit->state = HitCapsule_Enabled;
    ip->xDC8_word.flags.x16 = 1;
    ip->xDAA_flag.b2 = 0;
    hit->jobj = GET_JOBJ(ball);
    hit->scale = RADIUS * 1.15F;
    hit->b_offset.x = hit->b_offset.y = hit->b_offset.z = 0.0F;
    hit->x24 = 100;
    hit->x28 = 0;
    hit->x2C = 25;
    hit->element = HitElement_Fire;
    hit->x34 = 30;
    hit->sfx_severity = 2;
    hit->sfx_kind = 3;
    hit->x40_b0 = 0;                          /* attacks don't clash with it: they send it off */
    hit->x40_b1 = 0;
    hit->x40_b2 = hit->x40_b3 = 1;
    hit->x40_b4 = 0;
    hit->x41_b4 = hit->x41_b5 = hit->x41_b6 = hit->x41_b7 = 0;
    hit->x42_b0 = hit->x42_b1 = hit->x42_b2 = hit->x42_b3 = hit->x42_b4 = 0;
    hit->x42_b5 = 1;
    hit->x42_b6 = hit->x42_b7 = 0;
    hit->x43_b1 = 0;
    ball_hit_again(ball);
}

static void ball_fire(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const f32 speed = speed_of(ip);
    if (v->cooldown > 0) {
        return;
    }
    if (!v->burns && speed >= FIRE_ON) {
        ball_burn(ball, 1);
        lbAudioAx_800237A8(0x71, 0x7F, 0x40);
    } else if (v->burns && speed <= FIRE_OFF) {
        ball_burn(ball, 0);
        v->percent /= 2;
        v->smoke = 60;
    }
    if (v->burns) {
        const f32 fast = speed * 30.0F;
        HitCapsule* hit = &ip->x5D4_hitboxes[0].hit;
        const f32 a = atan2f(ip->x40_vel.y, fabsf(ip->x40_vel.x)) / DEG;
        it_80272460(hit, (u32) (2.0F + 0.1F * fast), ball);
        hit->kb_angle = (int) (a < 0.0F ? a + 360.0F : a);
        ip->facing_dir = ip->x40_vel.x < 0.0F ? -1.0F : 1.0F;
    } else if (v->smoke > 0 && (--v->smoke & 3) == 0) {
        efSync_Spawn(0x405, ball, &ip->pos);
    }
}

/* ---- the court's lines ---- */

/* The point of the court nearest to the ball, if they touch: how far in it is, and the way out. */
static f32 court_touch(f32 x, f32 y, f32 reach, f32* nx, f32* ny)
{
    const MapCollData* court = stage_info.coll_data;
    const int n = court->line_count;
    const MapLine* line = DP(court->lines);
    const Vec2_BE* at = DP(court->verts);
    f32 most = 0.0F;
    int i;
    for (i = 0; i < n; i++, line++) {
        const f32 ax = at[line->v0_idx].x, ay = at[line->v0_idx].y;
        const f32 bx = at[line->v1_idx].x - ax, by = at[line->v1_idx].y - ay;
        const f32 px = x - ax, py = y - ay;
        f32 t = (px * bx + py * by) / (bx * bx + by * by), dx, dy, d;
        t = t < 0.0F ? 0.0F : t > 1.0F ? 1.0F : t;
        dx = px - bx * t;
        dy = py - by * t;
        d = sqrtf(dx * dx + dy * dy);
        if (d < reach && reach - d > most && d > 0.0F) {
            most = reach - d;
            *nx = dx / d;
            *ny = dy / d;
        }
    }
    return most;
}

static void ball_bounce_sound(const BallVars* v)
{
    hoops_sfx(v->burns ? HOOPS_SFX_FIRE : HOOPS_SFX_BOUNCE);
}

static void ball_travel(HSD_GObj* ball, f32 x, f32 y)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const f32 gx = ip->pos.x - x, gy = ip->pos.y - y;
    const int steps = 1 + (int) (sqrtf(gx * gx + gy * gy) / STEP);
    f32 mx = gx / (f32) steps, my = gy / (f32) steps, hard = 0.0F, nx = 0.0F, ny = 0.0F, hx = 0.0F, hy = 1.0F;
    int i;
    for (i = 0; i < steps; i++) {
        const f32 was = y;
        f32 in;
        x += mx;
        y += my;
        /* through the ring? from above it is in; from below it isn't until something sends it down again */
        if (hoops_kind() == HOOPS_BASKET && v->scored < 0 && fabsf(x) >= HOOP_NEAR) {
            if (was >= HOOP_Y && y < HOOP_Y && v->may_score) {
                v->scored = x > 0.0F;
            } else if (was < HOOP_Y && y >= HOOP_Y) {
                v->may_score = 0;
            }
        }
        if ((in = court_touch(x, y, RADIUS, &nx, &ny)) > 0.0F) {
            const f32 into = ip->x40_vel.x * nx + ip->x40_vel.y * ny;
            x += nx * in;
            y += ny * in;
            if (into < 0.0F) {
                const f32 keep = v->burns ? BOUNCE_FIRE : BOUNCE;
                f32 rx = mx - 2.0F * (mx * nx + my * ny) * nx, ry = my - 2.0F * (mx * nx + my * ny) * ny;
                ip->x40_vel.x = (ip->x40_vel.x - 2.0F * into * nx) * keep;
                ip->x40_vel.y = (ip->x40_vel.y - 2.0F * into * ny) * keep;
                mx = rx * keep;
                my = ry * keep;
                if (-into > hard) {
                    hard = -into;
                    hx = nx;
                    hy = ny;
                }
                if (ny > FLAT && ip->x40_vel.y < SETTLE) {
                    ip->x40_vel.y = 0.0F;
                    my = 0.0F;
                    v->grounded = 1;
                }
            }
        }
    }
    if (hoops_kind() == HOOPS_BASKET && y > HOOP_Y + RADIUS * 2.0F && fabsf(x) < HOOP_NEAR) {
        v->may_score = 1;   /* over the rings and out of them: it may come down in one again */
    }
    ip->pos.x = x;
    ip->pos.y = y;
    if (hard > SETTLE) {
        const f32 speed = speed_of(ip);
        ball_bounce_sound(v);
        if (hard >= SQUASH_FROM) {
            ball_squash(ball, hx, hy);
            ip->xCC0 = 1.0F + 0.03F * speed * 30.0F;   /* and it stays there that many frames */
        }
    }
}

/* ---- states ---- */

static bool ball_no(HSD_GObj* ball)
{
    (void) ball;
    return false;
}

static void ball_still(HSD_GObj* ball)
{
    (void) ball;
}

static bool ball_fly_anim(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    if (v->cooldown > 0) {
        v->cooldown--;
    }
    if (v->safe > 0 && --v->safe == 0) {
        ip->xACC_itemHurtbox[0].state = HurtCapsule_Enabled;
    }
    if (v->percent_stay > 0) {
        v->percent_stay--;
    } else if (v->percent > 0 && speed_of(ip) <= FIRE_OFF) {
        v->percent--;
    }
    if (v->refresh > 0 && --v->refresh == 0) {
        ball_hit_again(ball);
    }
    ball_tint(ball);
    return false;
}

static void ball_camera(HSD_GObj* ball)
{
    const Item* ip = GET_ITEM(ball);
    CmSubject* cam = ip->x520_cameraBox;
    f32 t = (fabsf(ip->pos.x) - CAM_NEAR) / (CAM_AT - CAM_NEAR);
    if (cam == NULL) {
        return;
    }
    t = CAM_MORE * (t < 0.0F ? 0.0F : t > 1.0F ? 1.0F : t);
    cam->ext.h.x = cam->target_ext.h.x = -CAM_AROUND - (ip->pos.x < 0.0F ? t : 0.0F);
    cam->ext.h.y = cam->target_ext.h.y = CAM_AROUND + (ip->pos.x > 0.0F ? t : 0.0F);
}

static void ball_fly_phys(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    f32 nx = 0.0F, ny = 0.0F, speed;
    ball_camera(ball);
    if (v->barrel >= 0) {   /* in a barrel: it waits, then is shot straight down */
        ip->x40_vel.x = ip->x40_vel.y = 0.0F;
        ip->pos.x = v->barrel ? BARREL_X : -BARREL_X;
        ip->pos.y = BARREL_Y;
        if (--v->barrel_wait == 5) {
            lbAudioAx_800237A8(0x12A, 0x7F, v->barrel ? 0x60 : 0x20);
        }
        if (v->barrel_wait <= 0) {
            hoops_barrel_ball(v->barrel);
            HSD_JObjClearFlagsAll(GET_JOBJ(ball), JOBJ_HIDDEN);
            ip->xACC_itemHurtbox[0].state = HurtCapsule_Enabled;
            v->barrel = -1;
            v->cooldown = 0;
            v->barrel_wait = 30;
            v->may_score = 1;
            v->trail_n = 0;
            ip->x40_vel.y = HP(-180.0F);
            efSync_Spawn(0x405, ball, &ip->pos);
            lbAudioAx_8002411C(0x147);
        }
        return;
    }
    if (v->barrel_wait > 0) {
        v->barrel_wait--;
    }
    if (v->grounded) {
        ip->x40_vel.y = 0.0F;
        ip->x40_vel.x *= GROUND_KEEP;
        if (fabsf(ip->x40_vel.x) < GROUND_STOP) {
            ip->x40_vel.x = 0.0F;
            v->percent = 0;
        }
        if (!(court_touch(ip->pos.x, ip->pos.y, RADIUS + 0.3F, &nx, &ny) > 0.0F && ny > FLAT)) {
            v->grounded = 0;
        }
    } else if (ip->x40_vel.y > -FALL_MAX) {
        ip->x40_vel.y -= GRAVITY;
    }
    if (v->rises && ip->pos.y > RADIUS + 0.5F) {   /* back up from the pit, above the floor: over onto it */
        v->rises = 0;
        ip->x40_vel.x = ip->pos.x > 0.0F ? -TOSS : TOSS;
    }
    speed = speed_of(ip);
    if (speed > SPEED_MAX) {
        ip->x40_vel.x *= SPEED_MAX / speed;
        ip->x40_vel.y *= SPEED_MAX / speed;
    }
    ball_shape(ball);
    memmove(v->trail[1], v->trail[0], sizeof v->trail[0] * (TRAIL - 1));
    v->trail[0][0] = ip->pos.x;
    v->trail[0][1] = ip->pos.y;
    if (v->trail_n < TRAIL) {
        v->trail_n++;
    }
}

static void ball_barrels(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    const int side = ip->pos.x > 0.0F;
    const f32 dx = fabsf(ip->pos.x) - BARREL_X, dy = ip->pos.y - BARREL_Y;
    if (hoops_kind() != HOOPS_BASKET || v->barrel_wait > 0 || !hoops_barrel_free(side) ||
        dx * dx + dy * dy > 11.0F * 11.0F)
    {
        return;
    }
    ball_burn(ball, 0);
    v->barrel = (s8) side;
    v->barrel_wait = 90;
    v->trail_n = 0;
    v->grounded = 0;
    ip->x40_vel.x = ip->x40_vel.y = 0.0F;
    ip->xACC_itemHurtbox[0].state = HurtCapsule_Intangible;
    HSD_JObjSetFlagsAll(GET_JOBJ(ball), JOBJ_HIDDEN);
    hoops_barrel_ball(side);
    lbAudioAx_800237A8(0x129, 0x7F, side ? 0x60 : 0x20);
    efSync_Spawn(0x405, ball, &ip->pos);
}

/* After it has moved: what it met, where it is now. */
static bool ball_fly_coll(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    if (v->barrel >= 0) {
        return false;
    }
    ball_travel(ball, ip->pos.x - ip->x40_vel.x, ip->pos.y - ip->x40_vel.y);
    if (hoops_kind() == HOOPS_SOCCER && v->scored < 0 && fabsf(ip->pos.x) >= GOAL_LINE) {
        v->scored = ip->pos.x > 0.0F;
    }
    if (ip->pos.y < PIT_Y) {   /* fallen beside the court: thrown back up */
        const int right = ip->pos.x > 0.0F;
        if (v->burns) {
            ball_burn(ball, 0);
        }
        ip->pos.x = right ? PIT_X : -PIT_X;
        ip->pos.y = PIT_Y;
        ip->x40_vel.x = 0.0F;
        ip->x40_vel.y = HP(134.0F);
        v->rises = 1;
        v->cooldown = 40;
        v->trail_n = 0;
        lbAudioAx_800237A8(0x12A, 0x7F, right ? 0x60 : 0x20);
    }
    if (hoops_kind() == HOOPS_SOCCER && ip->pos.y > Stage_GetBlastZoneTopOffset() - 6.0F) {
        lbAudioAx_8002411C(0x147);
        hoops_ball_start(ball, 1);
        return false;
    }
    ball_barrels(ball);
    ball_fire(ball);
    return false;
}

static ItemStateTable ball_states[] = {
    { 0, ball_fly_anim, ball_fly_phys, ball_fly_coll },
    { 0, ball_no, ball_still, ball_no },
};

/* ---- hits ---- */

static bool ball_struck(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    /* the fighter, or whose projectile it was */
    HSD_GObj* by = ip->xCEC_fighterGObj != NULL ? ip->xCEC_fighterGObj : ip->xCF0_itemGObj;
    const f32 d = (f32) ip->xCA0;
    f32 p, power, angle;
    if (ip->msid != B_FLY || v->barrel >= 0) {
        return false;
    }
    if (by != NULL && ftLib_80086960(by)) {
        v->hitter = (s8) GET_FIGHTER(by)->player_idx;
    }
    v->percent = (s16) (v->percent + ip->xCA0 > 300 ? 300 : v->percent + ip->xCA0);
    v->percent_stay = PERCENT_STAY;
    p = (f32) v->percent;
    power = (p * 0.0669F + p * d * 0.0557F) * (v->burns ? 1.75F : 1.25F) + 26.0F;
    power *= 1.0F + speed_of(ip) * 30.0F * (v->burns ? 0.0012F : 0.004F);
    power = HP(power);
    power = power > SPEED_MAX ? SPEED_MAX : power;
    angle = ip->xCAC_angle == 361 ? (power < HP(32.0F) && v->grounded ? 0.0F : 44.0F) : (f32) ip->xCAC_angle;
    ip->x40_vel.x = cosf(angle * DEG) * power * (ip->xCCC_incDamageDirection > 0.0F ? -1.0F : 1.0F);
    ip->x40_vel.y = sinf(angle * DEG) * power;
    v->grounded = v->rises = 0;
    v->may_score = 1;
    v->refresh = REFRESH;
    ball_hit_again(ball);
    if (v->burns) {
        ip->xCC0 = 2.0F * it_8026B424(ip->xCA0);
    }
    ip->xC9C = v->percent;
    return false;
}

/* It hit someone, or their shield: back it goes. */
static bool ball_met(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    ip->x40_vel.x *= -BOUNCE;
    ip->x40_vel.y *= -BOUNCE;
    v->refresh = REFRESH;
    v->grounded = 0;
    ball_bounce_sound(v);
    return false;
}

static ItemLogicTable ball_logic = {
    .states = ball_states,
    .spawned = ball_still,
    .destroyed = ball_still,
    .dmg_dealt = ball_met,
    .dmg_received = ball_struck,
    .reflected = ball_met,
    .shield_bounced = ball_met,
    .hit_shield = ball_met,
};

/* ---- the game's item code (as Volleyball Mode's ball: it/item.c, it/it_26B1.c) ---- */

int mu_hoops_article(struct Article* article, int kind)
{
    if (kind != BALL_ARTICLE) {
        return 0;
    }
    ball_article = article;
    return 1;
}

int mu_hoops_item(Item* ip)
{
    if (!mu_hoops_now() || ip->kind != It_Kind_Old_Kuri || ball_article == NULL) {
        return mu_hazard_item(ip);   /* Hazard Mode's pieces */
    }
    ip->xC4_article_data = ball_article;
    ip->xB8_itemLogicTable = &ball_logic;
    return 1;
}

/* ---- for the match ---- */

HSD_GObj* hoops_ball_make(void)
{
    SpawnItem spawn;
    HSD_GObj* ball;
    Item* ip;
    CmSubject* cam;
    memset(&spawn, 0, sizeof spawn);
    spawn.kind = It_Kind_Old_Kuri;
    spawn.hold_kind = 8;
    spawn.pos.y = spawn.prev_pos.y = HP(2048.0F);
    spawn.facing_dir = 1.0F;
    spawn.x44_flag.b0 = 1;
    spawn.x48_ground_or_air = GA_Air;
    ball = mu_volley_item_create(&spawn);
    ip = GET_ITEM(ball);
    memset(vars(ball), 0, sizeof(BallVars));
    ip->kind = BALL_KIND;
    HSD_GObjGXLink_8039084C(ball);
    GObj_SetupGXLink(ball, ball_draw, 6, 0);
    cam = Camera_80029020();
    if (cam != NULL) {   /* the camera keeps it in view, and what is around it (ball_camera too) */
        cam->ext.h.x = cam->target_ext.h.x = -CAM_AROUND;
        cam->ext.h.y = cam->target_ext.h.y = CAM_AROUND;
        cam->ext.v.x = cam->target_ext.v.x = HP(1000.0F);
        cam->ext.v.y = cam->target_ext.v.y = HP(-600.0F);
        cam->pos = ip->pos;
        cam->bone_pos = ip->pos;
        ip->x520_cameraBox = cam;
        ip->xDCD_flag.b01 = 1;
    }
    return ball;
}

void hoops_ball_start(HSD_GObj* ball, int golden)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    memset(v, 0, sizeof *v);
    v->hitter = v->barrel = v->scored = -1;
    v->golden = (u8) golden;
    v->safe = SAFE;
    v->may_score = 1;
    ip->pos.x = 0.0F;
    ip->pos.y = golden ? HP(5632.0F) : HP(2048.0F);
    ip->pos.z = 0.0F;
    ip->x40_vel.x = ip->x40_vel.y = ip->x40_vel.z = 0.0F;
    ip->xC9C = 0;
    HSD_JObjClearFlagsAll(GET_JOBJ(ball), JOBJ_HIDDEN);
    Item_80268E5C(ball, B_FLY, ITEM_ANIM_UPDATE);
    it_802762BC(ip);
    it_802725D4(ball);
    ip->xACC_itemHurtbox[0].state = HurtCapsule_Intangible;
    ball_shape(ball);
    ball_tint(ball);
    hoops_sfx(HOOPS_SFX_START);
}

void hoops_ball_hide(HSD_GObj* ball)
{
    Item* ip = GET_ITEM(ball);
    BallVars* v = vars(ball);
    ball_burn(ball, 0);
    v->trail_n = 0;
    memset(&ip->x40_vel, 0, sizeof ip->x40_vel);
    HSD_JObjSetFlagsAll(GET_JOBJ(ball), JOBJ_HIDDEN);
    Item_80268E5C(ball, B_HID, ITEM_ANIM_UPDATE);
    ip->xACC_itemHurtbox[0].state = HurtCapsule_Intangible;
}

int hoops_ball_scored(HSD_GObj* ball)
{
    return vars(ball)->scored;
}

int hoops_ball_golden(HSD_GObj* ball)
{
    return vars(ball)->golden;
}

int hoops_ball_hitter(HSD_GObj* ball)
{
    return vars(ball)->hitter;
}

int hoops_ball_barrel(HSD_GObj* ball)
{
    return vars(ball)->barrel;
}
