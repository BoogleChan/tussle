/* Ironman's lines picked by their players (Rules::iron_pick, docs/ironman-mode-2026-12-24.md; the agreed mockup:
 * tools/melee_mockup/examples/ironman/, whose numbers these are). Part of mu_ironman.inc.
 * While the lines are picked the select has its grid back and every player of this PC their coin in hand: A puts the fighter
 * under it on the end of their line (none twice), B takes the last one back (or their confirmation), X fills the rest at
 * random, START confirms a full line. The line fills up on the door. The room says what may be seen (MuLobbyView::iron:
 * this PC's players' picks and their teammates'); everybody else's come as "?". Once all have confirmed, the lines come up as
 * any others do (mu_ir_deal).
 * SPDX-License-Identifier: GPL-2.0-or-later */

#define MU_IP_W 23.0f       /* a fighter's place on the door, five in a row */
#define MU_IP_H 19.0f
#define MU_IP_BOTTOM 392.0f /* the box on the door ends */
#define MU_IP_COUNT 383.0f  /* "3 of 10" */

enum { MU_IP_SMALL, MU_IP_ASK, MU_IP_LEFT, MU_IP_PERCENT, MU_IP_PERCENT_R, MU_IP_N };
static HSD_Text* mu_ip_text[MU_IP_N];
static u32 mu_ip_text_is;
static f32 mu_ip_ink[4][3];

static int mu_ip_mine(int i)   /* a player of this PC, picking */
{
    return mu_ip_on && i >= 0 && i < 4 && i < mu_lobby.ports && (mu_lobby.iron_mine >> i & 1);
}

static int mu_ip_full(int i)
{
    return mu_lobby.iron_picked[i] >= mu_lobby.iron[i].count;
}

static int mu_ip_done(int i)
{
    return mu_lobby.iron_done >> i & 1;
}

static int mu_ip_may(int i)   /* their coin is in hand over the fighters */
{
    return mu_ip_mine(i) && !mu_ip_done(i) && !mu_ip_full(i);
}

static int mu_ip_place(int i, int character)   /* where it is in the line, as far as this PC may know; -1 not in it */
{
    int k;
    for (k = 0; k < mu_lobby.iron_picked[i] && k < 25; k++) {
        if (mu_lobby.iron[i].line[k] == character) {
            return k;
        }
    }
    return -1;
}

/* The fighter a door shows: the last one picked, where that may be seen. */
static int mu_ip_face(int i)
{
    const int n = mu_lobby.iron_picked[i];
    return mu_lobby.port[i].kind == 1 && mu_lobby.iron[i].on && n > 0 && n <= 25 ? mu_lobby.iron[i].line[n - 1] : -1;
}

/* The coins held here for picking, where there is nothing to pick any more or the hand left the fighters (for the doors, the
 * settings, BACK): let go, nothing picked by it. */
static void mu_ip_drop(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        struct CSSCursorData* c = mnCharSel_804A0BC0[i];
        if (c != NULL && c->x5 == 1 && c->x6 == i && !(mu_ip_may(i) && c->x10 > 0.2f && c->x10 < 22.0f)) {
            c->x5 = 2;
            if (mnCharSel_804A0BD0[i] != NULL) {
                mnCharSel_804A0BD0[i]->x5 = 0;
            }
            mnCharSel_803F0DFC.doors[i].sel_icon = mnCharSel_803F0DFC.doors[i].sel_icon_prev = CSS_NONE;
            mnCharSel_8025D5AC(i, 0, 1);   /* the fighter it was over goes from the door (the last one picked comes back) */
            mu_lobby_tag(i);
        }
    }
}

static int mu_ip_under(int i)   /* the icon the coin is over, as the select finds it */
{
    const struct CSSCharModel* m = mnCharSel_804A0BD0[i];
    int k;
    for (k = 0; m != NULL && k < CSS_NONE; k++) {
        if (m->x8 > icons[k].bound_l && m->x8 < icons[k].bound_r && m->xC < icons[k].bound_u && m->xC > icons[k].bound_d &&
            icons[k].state >= 1)
        {
            return k;
        }
    }
    return -1;
}

static void mu_ip_add(int i)
{
    const int icon = mu_ip_under(i);
    HSD_JObj* j = NULL;
    if (icon < 0 || !mu_ip_may(i) || mu_ip_place(i, icons[icon].char_kind) >= 0) {
        lbAudioAx_80024030(3);
        return;
    }
    mu_lobby_iron_pick(i, 1, icons[icon].char_kind);
    lb_80011E24(mnCharSel_804D6CC0, &j, icons[icon].joint_id_vs, -1);   /* its flash and its name, as a pick's */
    if (j != NULL) {
        HSD_ForeachAnim(j, JOBJ_TYPE, TOBJ_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF, 10.0);
        icons[icon].anim_timer = 0xC;
    }
    lbAudioAx_80023870(icons[icon].sfx, 0x7F, 0x40, icon + 0x8A);
    lbAudioAx_800237A8(0xB8, 0x7F, 0x40);
}

/* A hand's buttons while its player picks: what the select may still do with them. */
static u32 mu_ip_hand(struct CSSCursorData* cursor, u32 trigger)
{
    const int i = cursor->x4;
    if (!mu_ip_mine(i) || mnCharSel_804D6CF6 != 0 || mnCharSel_803F0E8C[i].data->state != 0 || mu_lobby.profile_port == i ||
        (cursor->x5 == 1 && cursor->x6 != i))
    {
        return trigger;
    }
    if (trigger & HSD_PAD_B) {
        if (mu_ip_done(i) || mu_lobby.iron_picked[i] != 0) {
            mu_lobby_iron_pick(i, 2, 0);
            lbAudioAx_80024030(0);
        }
    } else if (trigger & HSD_PAD_X) {
        if (mu_ip_may(i)) {
            mu_lobby_iron_pick(i, 3, 0);
            lbAudioAx_800237A8(0xB8, 0x7F, 0x40);
        } else {
            lbAudioAx_80024030(3);
        }
    } else if ((trigger & HSD_PAD_A) && cursor->x10 > 0.2f && cursor->x10 < 22.0f) {
        if (cursor->x5 == 1) {
            mu_ip_add(i);
        } else {
            lbAudioAx_80024030(3);   /* the line is full, or confirmed */
        }
        trigger &= ~(u32) HSD_PAD_A;
    } else if (cursor->x5 == 1) {
        trigger &= ~(u32) HSD_PAD_A;
    }
    return trigger & ~(u32) (HSD_PAD_B | HSD_PAD_X | HSD_PAD_Y);
}

/* The coin in hand is over no fighter: the door shows the last one picked. */
static void mu_ip_idle(int i)
{
    const int face = mu_ip_mine(i) ? mu_ip_face(i) : -1, icon = face >= 0 ? mu_lobby_icon_of(face) : CSS_NONE;
    if (icon < CSS_NONE) {
        mnCharSel_803F0DFC.doors[i].sel_icon = (u8) icon;
        mnCharSel_803F0DFC.doors[i].sel_icon_prev = (u8) icon;   /* (else the move's sound, every frame) */
        mnCharSel_8025DB34((u8) i);
    } else if (mu_ip_mine(i)) {
        mu_lobby_tag(i);   /* no fighter yet: their name all the same */
    }
}

static int mu_ip_start(int p)   /* START: 1 when it was for the line */
{
    if (!mu_ip_on) {
        return 0;
    }
    if (mu_ip_mine(p) && !mu_ip_done(p) && mu_ip_full(p)) {
        mu_lobby_iron_pick(p, 4, 0);
        lbAudioAx_80024030(1);
    } else if (!mu_ip_done(p)) {
        lbAudioAx_80024030(3);
    }
    return 1;
}

static void mu_ip_words_free(void)
{
    int i;
    for (i = 0; i < MU_IP_N; i++) {
        mu_mode_free(&mu_ip_text[i]);
    }
    mu_ip_text_is = 0;
}

/* The grid for the lines, or the lines for the grid. */
static void mu_ip_go(int on)
{
    int i;
    mu_ip_on = (u8) on;
    mu_ip_words_free();
    mu_ir_step = mu_ir_known = mu_ir_geo = 0;
    mu_ir_end = mu_lobby.iron_end_serial;
    for (i = 0; i < 4; i++) {
        mu_ir_row[i].on = 0;
    }
    mu_ir_coin_seen = 0;
    if (on) {
        mu_ir_coins_back();
    } else {
        mu_ip_drop();
    }
    mu_ir_grid(!on);
}

/* ---- drawing: on the grid the place each fighter has in this PC's players' lines; on the doors the lines ---- */

static int mu_ip_strip(int i)   /* the door has the line on it */
{
    return mu_ip_on && i < mu_lobby.ports && mu_lobby.iron[i].on && (mu_lobby.port[i].kind == 1 || mu_lobby.port[i].kind == 2 || mu_lobby.port[i].kind == 3) && !mu_rp_moves(i) &&
           mnCharSel_803F0E8C[i].data != NULL && mnCharSel_803F0E8C[i].data->state == 0 && mu_lobby.profile_port != i &&
           mu_lobby_win_want(i) == 0;
}

static int mu_ip_left(int i)   /* the door says what its player starts the next match with: when that isn't afresh */
{
    return mu_ir_on && !mu_ip_on && mu_ir_over == 0 && mu_ir_end == mu_lobby.iron_end_serial && i < mu_lobby.ports &&
           mu_ir_row[i].on && !mu_ir_row[i].out && mu_ir_row[i].face >= 0 && !mu_rp_moves(i) && mu_lobby.phase == 0 &&
           mnCharSel_803F0E8C[i].data != NULL && mnCharSel_803F0E8C[i].data->state == 0 && mu_lobby.profile_port != i &&
           mu_lobby_win_want(i) == 0 &&
           (mu_lobby.iron_left_percent[i] != 0 ||
            (mu_lobby.rule_mode == 1 && mu_lobby.iron_left_stocks[i] != 0 && mu_lobby.iron_left_stocks[i] < mu_lobby.rule_stocks));
}

static void mu_ip_mark(int i, int k, f32* x, f32* y)   /* a corner of the icon for each port */
{
    *x = 320.0f + 0.5f * (icons[k].bound_l + icons[k].bound_r) / MU_CT_PX_X + (i & 1 ? 19.0f : -19.0f);
    *y = 240.0f - 0.5f * (icons[k].bound_u + icons[k].bound_d) / MU_MODE_PX + (i & 2 ? 18.0f : -18.0f);
}

static void mu_ip_spot(int i, int k, f32* x, f32* y)   /* the middle of the line's k'th place on the door */
{
    const int n = mu_lobby.iron[i].count, deep = (n + 4) / 5, wide = n - k / 5 * 5 < 5 ? n - k / 5 * 5 : 5;
    *x = MU_CT_CX(i) - (f32) wide * MU_IP_W * 0.5f + ((f32) (k % 5) + 0.5f) * MU_IP_W;
    *y = 374.0f - (f32) deep * MU_IP_H + ((f32) (k / 5) + 0.5f) * MU_IP_H;
}

static void mu_ip_draw(void)
{
    int i, k;
    for (k = 0; k < CSS_NONE && mu_ip_on && !mu_mode_open; k++) {
        const f32 mx = 320.0f + 0.5f * (icons[k].bound_l + icons[k].bound_r) / MU_CT_PX_X;
        const f32 my = 240.0f - 0.5f * (icons[k].bound_u + icons[k].bound_d) / MU_MODE_PX;
        int us = 0, in = 0;
        for (i = 0; i < 4; i++) {
            if (mu_ip_mine(i)) {
                us++;
                in += mu_ip_place(i, icons[k].char_kind) >= 0;
            }
        }
        if (us != 0 && in == us) {   /* nobody here can take it any more */
            mu_ct_rect(mx - 30.0f, my - 28.0f, mx + 30.0f, my + 28.0f, 0.0f, 0.0f, 0.0f, 0.62f);
        }
        for (i = 0; i < 4 && in != 0; i++) {
            if (mu_ip_mine(i) && mu_ip_place(i, icons[k].char_kind) >= 0) {
                f32 x, y;
                mu_ip_mark(i, k, &x, &y);
                mu_ct_rect(x - 10.0f, y - 8.0f, x + 10.0f, y + 8.0f, 0.03f, 0.03f, 0.05f, 0.9f);
            }
        }
    }
    for (i = 0; i < 4; i++) {
        const f32 cx = MU_CT_CX(i);
        if (mu_ip_strip(i)) {
            const MuIronLine* l = &mu_lobby.iron[i];
            const int n = l->count, have = mu_lobby.iron_picked[i];
            if (mu_lobby.port[i].kind != 1) {   /* a CPU's is random */
                mu_ct_rect(cx - 47.0f, 330.0f, cx + 48.0f, 350.0f, 0.04f, 0.04f, 0.06f, 0.8f);
                continue;
            }
            mu_ct_rect(cx - 60.0f, 371.0f - (f32) ((n + 4) / 5) * MU_IP_H, cx + 60.0f, MU_IP_BOTTOM, 0.03f, 0.03f, 0.05f, 0.78f);
            for (k = 0; k < n; k++) {
                f32 x, y;
                mu_ip_spot(i, k, &x, &y);
                mu_ct_rect(x - 10.5f, y - 8.6f, x + 10.5f, y + 8.6f, 1.0f, 1.0f, 1.0f, k == have && !mu_ip_done(i) ? 0.3f : 0.1f);
            }
            for (k = 0; k < have && k < n; k++) {
                if (l->line[k] >= 0) {
                    f32 x, y;
                    mu_ip_spot(i, k, &x, &y);
                    mu_ct_icon_in(l->line[k], x - 9.0f, y - 9.0f, 18.0f, 18.0f, 1.0f);
                }
            }
        } else if (mu_ip_left(i)) {
            const f32 y = mu_lobby.port[i].kind == 2 ? 352.0f : 351.0f;
            const int stocks = mu_lobby.rule_mode == 1 && mu_lobby.iron_keep_stocks ? mu_lobby.iron_left_stocks[i] : 0;
            const int few = stocks <= 4, percent = mu_lobby.iron_keep_percent;
            f32 x = percent ? cx - 52.0f : cx - (few ? (f32) stocks * 8.0f : 20.0f);
            mu_ct_rect(cx - 56.0f, y - 10.0f, cx + 57.0f, y + 10.0f, 0.04f, 0.04f, 0.06f, 0.82f);
            for (k = 0; k < (few ? stocks : 1); k++, x += 16.0f) {
                mu_ct_icon_in(mu_ir_row[i].face, x, y - 8.0f, 16.0f, 16.0f, 1.0f);
            }
        }
    }
}

/* What the words show, in a number: they are written again when it changes. */
static u32 mu_ip_sum(void)
{
    u32 h = 2166136261u;
    int i, k;
#define MU_IP_MIX(v) (h = (h ^ (u32) (v)) * 16777619u)
    MU_IP_MIX(mu_ip_on | mu_mode_open << 1);
    for (i = 0; i < 4; i++) {
        const int strip = mu_ip_strip(i), left = mu_ip_left(i);
        MU_IP_MIX(strip | left << 1 | mu_ip_mine(i) << 2 | mu_lobby.port[i].kind << 3);
        if (strip || mu_ip_mine(i)) {
            MU_IP_MIX(mu_lobby.iron[i].count | mu_lobby.iron_picked[i] << 8 | mu_ip_done(i) << 16);
            for (k = 0; k < mu_lobby.iron_picked[i] && k < 25; k++) {
                MU_IP_MIX(mu_lobby.iron[i].line[k] + 1);
            }
            for (k = 0; k < 3; k++) {
                MU_IP_MIX((u8) mu_ip_ink[i][k]);
            }
        }
        if (left) {
            MU_IP_MIX(mu_lobby.iron_left_stocks[i] | mu_lobby.iron_left_percent[i] << 8 | mu_lobby.iron_keep_stocks << 20 |
                      mu_lobby.iron_keep_percent << 21);
        }
    }
#undef MU_IP_MIX
    return h | 1;
}

static void mu_ip_say(int kind, f32 x, f32 y, const char* s, const GXColor* c)
{
    static const struct { f32 sx, sy, w; u8 align; } is[MU_IP_N] = {
        { 0.46f, 0.5f, 112.0f, 1 }, { 0.5f, 0.54f, 20.0f, 1 }, { 0.46f, 0.5f, 40.0f, 0 }, { 0.52f, 0.56f, 102.0f, 1 }, { 0.52f, 0.56f, 42.0f, 2 },
    };
    if (mu_ip_text[kind] == NULL) {
        mu_ip_text[kind] = mu_ct_text_new(is[kind].sx, is[kind].sy, is[kind].w, is[kind].align);
        if (mu_ip_text[kind] == NULL) {
            return;
        }
        mu_ip_text[kind]->hidden = 0;
    }
    mu_ct_put(mu_ip_text[kind], x, y, s, c);
}

static void mu_ip_words(void)
{
    static const GXColor green = { 90, 230, 110, 255 }, gold = { 255, 204, 0, 255 };
    char s[24];
    u32 sum;
    int i, k;
    for (i = 0; i < 4 && mu_ip_on; i++) {
        mu_ir_color(i, mu_ip_ink[i]);
    }
    sum = mu_ip_sum();
    if (sum == mu_ip_text_is || mu_ir_carrier == NULL) {
        return;
    }
    mu_ip_words_free();
    mu_ip_text_is = sum;
    for (i = 0; i < 4; i++) {
        const f32 cx = MU_CT_CX(i);
        if (mu_ip_mine(i) && !mu_mode_open) {
            GXColor ink;
            ink.r = mu_ir_u8(mu_ip_ink[i][0]);
            ink.g = mu_ir_u8(mu_ip_ink[i][1]);
            ink.b = mu_ir_u8(mu_ip_ink[i][2]);
            ink.a = 255;
            for (k = 0; k < mu_lobby.iron_picked[i] && k < 25; k++) {
                const int c = mu_lobby.iron[i].line[k], icon = c >= 0 ? mu_lobby_icon_of(c) : CSS_NONE;
                if (icon < CSS_NONE) {
                    f32 x, y;
                    mu_ip_mark(i, icon, &x, &y);
                    snprintf(s, sizeof s, "%d", k + 1);
                    mu_ip_say(MU_IP_SMALL, x, y, s, &ink);
                }
            }
        }
        if (mu_ip_strip(i)) {
            const int n = mu_lobby.iron[i].count, have = mu_lobby.iron_picked[i];
            if (mu_lobby.port[i].kind != 1) {
                mu_ip_say(MU_IP_SMALL, cx + 1.0f, 340.0f, "Random line", &mu_ct_soft);
                continue;
            }
            for (k = 0; k < have && k < n; k++) {
                if (mu_lobby.iron[i].line[k] < 0) {
                    f32 x, y;
                    mu_ip_spot(i, k, &x, &y);
                    mu_ip_say(MU_IP_ASK, x, y, "?", &mu_ct_soft);
                }
            }
            if (mu_ip_done(i)) {
                mu_ip_say(MU_IP_SMALL, cx, MU_IP_COUNT, "Ready", &green);
            } else if (have >= n) {
                mu_ip_say(MU_IP_SMALL, cx, MU_IP_COUNT, mu_ip_mine(i) ? "START - Ready" : "Choosing", &gold);
            } else {
                snprintf(s, sizeof s, "%d of %d", have, n);
                mu_ip_say(MU_IP_SMALL, cx, MU_IP_COUNT, s, &mu_ct_white);
            }
        } else if (mu_ip_left(i)) {
            const f32 y = mu_lobby.port[i].kind == 2 ? 352.0f : 351.0f;
            const int stocks = mu_lobby.rule_mode == 1 && mu_lobby.iron_keep_stocks ? mu_lobby.iron_left_stocks[i] : 0;
            const int percent = mu_lobby.iron_left_percent[i];
            if (stocks > 4) {
                snprintf(s, sizeof s, "x %d", stocks);
                mu_ip_say(MU_IP_LEFT, mu_lobby.iron_keep_percent ? cx - 32.0f : cx, y, s, &mu_ct_white);
            }
            if (mu_lobby.iron_keep_percent) {   /* redder the more of it, as the match's */
                const f32 g = 1.0f - (percent < 150 ? (f32) percent / 200.0f : 0.75f);
                const f32 b = 1.0f - (percent < 110 ? (f32) percent / 130.0f : 0.85f);
                GXColor hot;
                hot.r = hot.a = 255;
                hot.g = mu_ir_u8(255.0f * g);
                hot.b = mu_ir_u8(255.0f * b);
                snprintf(s, sizeof s, "%d%%", percent);
                mu_ip_say(stocks != 0 ? MU_IP_PERCENT_R : MU_IP_PERCENT, stocks != 0 ? cx + 54.0f : cx + 1.0f, y, s, &hot);
            }
        }
    }
}
