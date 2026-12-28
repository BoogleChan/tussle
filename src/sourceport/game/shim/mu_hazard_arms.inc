/* What a still's fighter holds or swings that isn't of its own model: Ness's bat and yo-yo, Mr. Game & Watch's things, a
 * cape, a parasol, Kirby's hammer and Final Cutter, Sheik's chain. Part of mu_hazard_wire.c.
 *
 * - The game draws them as items: a model from the fighter's own file (its list of articles), one of the article's
 *   animations, and one joint of it set on the joint that holds it (it_80274F48). The same is done here, for one frame,
 *   and its joints go on the end of W.body's, from W.arm on. Which, where and which frame: mu_hazard_moves.h.
 * - A chain and a yo-yo's string are links in a row (it_802BCB88, it_802BFAFC): here from the move's last hit straight back
 *   to the hand. In a match they give a little.
 * - The Final Cutter's blade is an effect, from Kirby's effect file.
 * SPDX-License-Identifier: GPL-2.0-or-later */

static int joint_of_part(int kind, int part)   /* as a match counts parts: without those the game adds to the model */
{
    int i, n = part;
    for (i = 0; i < part; i++) {
        n -= ftParts_8007506C(kind, i) != 0;
    }
    return n < W.arm ? n : 0;
}

static int arm_end(int n)   /* the joint after all that hang on n */
{
    int i = n + 1;
    while (i < W.body.joints && W.body.j[i].up >= n) {
        i++;
    }
    return i;
}

static void arm_value(void* joint, u32 type, HSD_ObjData* v)
{
    Joint* j = joint;
    if (type == HSD_A_J_BRANCH || type == HSD_A_J_NODE) {
        const int n = (int) (j - W.body.j), end = type == HSD_A_J_NODE ? n + 1 : arm_end(n);
        int i;
        for (i = n; i < end; i++) {
            W.body.j[i].hidden = !(v->fv > 0.5F);
        }
        return;
    }
    track_value(joint, type, v);
}

static void arm_attack(HSD_AnimJoint* a, HSD_Joint* d, f32 frame)
{
    for (; a != NULL && d != NULL; a = DP(a->next), d = DP(d->next)) {
        HSD_AObjDesc* o = DP(a->aobjdesc);
        HSD_FObjDesc* t = o != NULL ? DP(o->fobjdesc) : NULL;
        for (; t != NULL; t = DP(t->next)) {
            HSD_FObj f;
            memset(&f, 0, sizeof f);
            f.ad_head = DP(t->ad);
            f.length = t->length;
            f.startframe = (s16) t->startframe;
            f.obj_type = t->type;
            f.frac_value = t->frac_value;
            f.frac_slope = t->frac_slope;
            HSD_FObjReqAnimAll(&f, frame);
            HSD_FObjInterpretAnimAll(&f, &W.body.j[joint_at(&W.body, d)], (void*) arm_value, 0.0F);
        }
        arm_attack(DP(a->child), DP(d->child), frame);
    }
}

static int arm_add(HSD_Joint* d)   /* its joints, not placed yet */
{
    const int first = W.body.joints;
    int i;
    joints_of(&W.body, d, -1);
    for (i = first; i < W.body.joints; i++) {
        W.body.j[i].hidden = (W.body.j[i].d->flags & JOBJ_HIDDEN) != 0;
    }
    return first;
}

/* The joint "on" sits where "hand" is and turns with it; it keeps its own size. */
static void arm_put(int first, int on, Mtx root, Mtx hand)
{
    int i, r, c;
    for (i = first; i < W.body.joints; i++) {
        Joint* j = &W.body.j[i];
        Mtx own;
        srt(own, j->s, j->r, j->t);
        PSMTXConcat(j->up >= 0 ? W.body.j[j->up].at : root, own, j->at);
        if (i == on && hand != NULL) {
            for (c = 0; c < 3; c++) {
                f32 has = 0.0F, is = 0.0F;
                for (r = 0; r < 3; r++) {
                    has += hand[r][c] * hand[r][c];
                    is += j->at[r][c] * j->at[r][c];
                }
                has = has > 1e-10F ? sqrtf(is / has) : 0.0F;
                for (r = 0; r < 3; r++) {
                    j->at[r][c] = hand[r][c] * has;
                }
            }
            for (r = 0; r < 3; r++) {
                j->at[r][3] = hand[r][3];
            }
        }
    }
}

/* it_802A6DC8: a link at a place, along a way. */
static void link_put(HSD_Joint* d, const f32* at, const f32* way, f32 size)
{
    f32 up[3] = { 0.0F, 1.0F, 0.0F }, side[3];
    Mtx m;
    int r;
    if (fabsf(way[1]) > 0.9999F) {
        up[0] = way[1] > 0.0F ? -1.0F : 1.0F;
        up[1] = 0.0F;
    }
    cross(up, way, side);
    cross(way, side, up);
    unit(side);
    unit(up);
    for (r = 0; r < 3; r++) {
        m[r][0] = side[r] * size;
        m[r][1] = up[r] * size;
        m[r][2] = way[r] * size;
        m[r][3] = at[r];
    }
    arm_put(arm_add(d), -1, m, NULL);
}

/* A chain or a string from the hand to the move's last hit. links: the article's own list of what it is made of. */
static void links_put(const HzMove* s, const u8* links, int yoyo, Mtx hand)
{
    const HzMoveHit* tip = &hz_move_hit[s->first + s->hits - 1];
    const f32 step = float_at(links + (yoyo ? 0x0C : 0x04)), fore[3] = { 1.0F, 0.0F, 0.0F };
    HSD_Joint* one = DP(*(const DISC_PTR(HSD_Joint)*) (links + (yoyo ? 0x50 : 0x64)));
    HSD_Joint* last = DP(*(const DISC_PTR(HSD_Joint)*) (links + (yoyo ? 0x54 : 0x68)));
    f32 at[3], from[3], way[3], go;
    int i, k;
    at[0] = (f32) (tip->x + s->mid[0]) * 0.01F;
    at[1] = (f32) (tip->y + s->mid[1]) * 0.01F;
    at_of(hand, from);
    at[2] = from[2];
    sub(at, from, way);
    go = len(way);
    unit(way);
    link_put(last, at, yoyo ? fore : way, yoyo ? 1.0F : step);
    for (i = 1; step > 0.0F && (f32) i * step < go + 0.05F && W.body.joints < JOINTS; i++) {
        f32 p[3];
        for (k = 0; k < 3; k++) {
            p[k] = at[k] - way[k] * (f32) i * step;
        }
        link_put(one, p, way, step);
    }
}

static void arm_pose(const HzMove* s, int kind)
{
    const HzHeld* h = &s->held;
    MtxPtr hand;
    HSD_Joint* d;
    HSD_AnimJoint* a = NULL;
    Mtx root;
    f32 size = 1.0F;
    int first, on = 0;
    if (h->how == HZ_HOLDS_NOTHING) {
        return;
    }
    hand = W.body.j[joint_of_part(kind, h->part)].at;
    if (h->how == HZ_HOLDS_EFFECT) {   /* its table: from the third word on, five each: how long, the joints, their animation */
        const u32 used = OSRoundUp32B(W.file_used + W.move_size), got = read_whole("EfKbData.dat", W.file + used, FILE_ROOM - used);
        const u8* table = got != 0 ? first_of(&W.effects, W.file + used, got) : NULL;
        if (table == NULL) {
            return;
        }
        table += 8 + 20 * h->article;
        d = DP(*(const DISC_PTR(HSD_Joint)*) (table + 4));
        a = DP(*(const DISC_PTR(HSD_AnimJoint)*) (table + 8));
    } else {
        const Article* it = DP(((const DISC_PTR(Article)*) DP(W.data->x48_items))[h->article]);
        const ItemModelDesc* model = DP(it->x10_modelDesc);
        if (h->how == HZ_HOLDS_CHAIN || h->how == HZ_HOLDS_YOYO) {
            links_put(s, DP(it->x4_specialAttributes), h->how == HZ_HOLDS_YOYO, hand);
            return;
        }
        d = DP(model->x0_joint);
        on = model->x8_bone_attach_id;
        size = DP(it->x0_common_attr)->x60_scale;
        if (h->anim >= 0) {
            a = DP(DP(it->xC_itemStates)->x0_itemStateDesc[h->anim].x0_anim_joint);
        }
    }
    first = arm_add(d);
    if (h->how != HZ_HOLDS_EFFECT) {   /* its root takes the article's size, whatever its own (it_8026BAE8) */
        W.body.j[first].s[0] = W.body.j[first].s[1] = W.body.j[first].s[2] = 1.0F;
    }
    arm_attack(a, d, (f32) h->frame);
    if (h->how == HZ_HOLDS_NUMBER && first + 2 < W.body.joints) {   /* it_802C78B8: to be read as he faces right */
        W.body.j[first + 2].r[1] = 3.1415927F;
    }
    if (whose[s->of].kind == Ft_Kind_GameWatch) {   /* it_8027CE64: which joints are the thing and which its outline */
        const Article* it = DP(((const DISC_PTR(Article)*) DP(W.data->x48_items))[h->article]);
        const u8* lists = DP(*(const DISC_PTR(u8)*) DP(it->x4_specialAttributes));
        const u8 *thing = DP(*(const DISC_PTR(u8)*) (lists + 4)), *line = DP(*(const DISC_PTR(u8)*) (lists + 12));
        int i, seen = 0;
        for (i = 0; i < (int) be16(lists); i++) {
            seen |= first + thing[i] < W.body.joints && !W.body.j[first + thing[i]].hidden;
        }
        if (!seen && first + thing[0] < W.body.joints) {   /* the manhole: its script shows it, not its animation */
            W.body.j[first + thing[0]].hidden = 0;
        }
        for (i = 0; i < (int) be16(lists + 8); i++) {
            if (first + line[i] < W.body.joints) {
                W.body.j[first + line[i]].hidden = 1;
            }
        }
    }
    sized_turned(root, size);
    if (h->how == HZ_HOLDS_UNDER) {   /* the trampoline: on the ground he left (ftGw_SpecialHi_ItemRescueSetup) */
        arm_put(first, -1, root, NULL);
    } else {
        arm_put(first, first + on, root, hand);
    }
}

static void arm_skin(void)
{
    int i;
    for (i = W.arm; i < W.body.joints; i++) {
        const HSD_Joint* d = W.body.j[i].d;
        HSD_DObjDesc* o = d->flags & (JOBJ_SPLINE | JOBJ_PTCL) || W.body.j[i].hidden ? NULL : DP(d->u.dobjdesc);
        for (; o != NULL; o = DP(o->next)) {
            HSD_PObjDesc* mesh;
            for (mesh = DP(o->pobjdesc); mesh != NULL; mesh = DP(mesh->next)) {
                Hang h;
                hang_make(&h, &W.body, i, mesh, NULL);
                mesh_read(mesh, skin_tri, &h);
            }
        }
    }
}
