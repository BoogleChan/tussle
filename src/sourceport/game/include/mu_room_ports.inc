/* A lobby room's character select: its ports as the Training CE events' select has them, and how somebody comes in and
 * goes out. Included by mu_press_start.inc, whose sign, places and hands it uses, after mu_event_select.inc, whose window
 * it opens. docs/lobby-ports-2026-12-23.md; the mockup: tools/melee_mockup/examples/lobby-ports/.
 *
 * A free port is only the sign. Coming in, its ring stands up into the door's frame (0-14), the shut door unfolds from its
 * middle line inside it (7-14), and Melee's own shutters open through it (14-44); JOINED turns away at 34. Going out, the
 * shutters close (0-30), the door folds away (28-35), the ring comes back (26-33) and lies down again (32-48). A change in
 * the middle of another goes on from where the door is.
 * The doors, the picks and the requests are the lobby's (mu_lobby_css_frame): this moves what is seen, from one place, the
 * door's own drawing (mnCharSel_8025DB34 asks mu_rp_change).
 * SPDX-License-Identifier: GPL-2.0-or-later */

enum { MU_RP_REST, MU_RP_IN, MU_RP_OUT };
#define MU_RP_OPENS 14      /* coming in: the shutters start, for vanilla's 30 frames */
#define MU_RP_FOLDS 28      /* going out */
#define MU_RP_IN_END 46
#define MU_RP_OUT_END 58
#define MU_RP_RED 40
#define MU_RP_NOTE 150

typedef struct {
    u8 go, cpu;         /* MU_RP_*; a CPU's door */
    u8 t;               /* its frames */
    u8 panel;           /* the CPU level waits for the door to be open */
    u8 asked;           /* somebody is asked to it */
    s8 who;             /* their fighter, for the icon */
    u8 wait;            /* frames they have been */
    u8 red, note;       /* they said no: the ring's red, and the words */
    char no[24];
} MuRpPort;
static MuRpPort mu_rp[4];
static u8 mu_rp_quiet;                  /* frames the doors still change as vanilla's: who is there already comes in at once */
static u8 mu_rp_was_playing, mu_rp_was_phase;
static u8 mu_rp_name_a[4];
static u32 mu_rp_wore[5];               /* each of this PC's players' last profile put on (MuLobbyPortInfo::wear), by local */

static f32 mu_rp_span(int t, int a, int b)
{
    return t <= a ? 0.0f : t >= b ? 1.0f : (f32) (t - a) / (f32) (b - a);
}

static f32 mu_rp_smooth(f32 u)
{
    return u * u * (3.0f - 2.0f * u);
}

/* How far port i's door is through vanilla's motion: 0-30 opening, 40-70 shutting. */
static int mu_rp_door_at(int i)
{
    const MuRpPort* p = &mu_rp[i];
    const int t = p->go == MU_RP_IN ? p->t - MU_RP_OPENS : p->t;
    return (p->go == MU_RP_OUT ? 40 : 0) + (t < 0 ? 0 : t > 30 ? 30 : t);
}

/* How much of it there is: 0 none, 1 all, between while it folds on its middle line. */
static f32 mu_rp_unfolded(int i)
{
    const MuRpPort* p = &mu_rp[i];
    f32 u;
    if (i >= mu_lobby.ports) {
        return 1.0f;    /* a port the room hasn't got: a shut door, as before */
    }
    if (p->go == MU_RP_REST) {
        return mnCharSel_803F0DFC.doors[i].p_kind != 3 ? 1.0f : 0.0f;
    }
    if (p->go == MU_RP_IN) {
        if (p->t < 7 || p->t >= MU_RP_OPENS) {
            return p->t < 7 ? 0.0f : 1.0f;
        }
        u = 1.0f - mu_rp_span(p->t, 7, 14);
        u = 1.0f - u * u;
    } else {
        if (p->t <= MU_RP_FOLDS || p->t >= 35) {
            return p->t >= 35 ? 0.0f : 1.0f;
        }
        u = 1.0f - mu_rp_span(p->t, MU_RP_FOLDS, 35);
        u = u * u;
    }
    return u < 0.03f ? 0.03f : u;
}

static int mu_rp_there(int i)
{
    return mu_rp_unfolded(i) >= 1.0f;
}

static int mu_rp_leaves(int i)
{
    return mu_rp_on && i < 4 && mu_rp[i].go == MU_RP_OUT;
}

/* Its player has left, by the room or already on the door: their colour stays on it while it shuts. */
static int mu_rp_keeps_color(int i)
{
    return mu_rp_leaves(i) || (mu_rp_on && mu_rp_quiet == 0 && mu_lobby_have && i < mu_lobby.ports &&
                               mu_lobby.port[i].kind == 0 && mnCharSel_803F0DFC.doors[i].p_kind != 3);
}

static int mu_rp_moves(int i)
{
    return mu_rp_on && i < 4 && mu_rp[i].go != MU_RP_REST;
}

/* The shutters and the CPU level where the motion has them (8025DB34 starts vanilla's from the beginning). */
static void mu_rp_door_set(int i)
{
    CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
    const MuRpPort* p = &mu_rp[i];
    const int at = mu_rp_door_at(i), left = 30 - at % 40;
    HSD_JObj* j = NULL;
    if (p->go == MU_RP_REST) {
        return;
    }
    lb_80011E24(mnCharSel_804D6CC0, &j, d->door_joint, -1);
    HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF, (f32) at);
    HSD_JObjAnimAll(j);
    d->dooranim_timer = 0;
    if (left == 0 || (p->go == MU_RP_IN && p->t < MU_RP_OPENS)) {
        HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjStopAnim, AOBJ_ARG_AOV, 0, 0);
    } else {
        d->dooranim_timer = (u8) left;
    }
}

/* The CPU level's (or handicap's) panel: held shut until the door is open, then vanilla's own 10 frames. */
static void mu_rp_panel(int i, int open)
{
    CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
    const int cpu = d->p_kind == 1, how = gmMainLib_GetGameRules()->handicap;
    HSD_JObj* j = NULL;
    if (!cpu && how == 0) {
        return;   /* (one going away plays on) */
    }
    lb_80011E24(mnCharSel_804D6CC0, &j, d->slidername_joint, -1);
    HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF,
                    how == 0 ? 40.0f : how == 2 ? (cpu ? 20.0f : 0.0f) : cpu ? 80.0f : 60.0f);
    HSD_JObjAnimAll(j);
    if (!open) {
        HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjStopAnim, AOBJ_ARG_AOV, 0, 0);
    }
    d->slideranim_timer = open ? 10 : 0;
}

/* The door's kind is about to be drawn: 1 when nothing of it is (its door is on its way out as its player left it).
 * A change between shut and open begins a motion; one between a player and a CPU opens the door again. */
static int mu_rp_change(int i)
{
    CSSDoor* d;
    MuRpPort* p;
    int was, now;
    if (!mu_rp_on || i > 3) {
        return 0;
    }
    d = &mnCharSel_803F0DFC.doors[i];
    p = &mu_rp[i];
    was = CSS_LOOK(d->p_kind_prev);
    now = CSS_LOOK(d->p_kind);
    if (was == now) {
        return p->go == MU_RP_OUT && now == 3;
    }
    if (mu_rp_quiet != 0 || i >= mu_lobby.ports) {
        p->go = MU_RP_REST;
        return 0;
    }
    if (now == 3) {
        const int k = MU_RP_OPENS - p->t;
        p->t = (u8) (p->go != MU_RP_IN ? 0 : k > 0 ? MU_RP_FOLDS + (k < 7 ? k : 7)
                     : 28 - 28 * (mu_rp_door_at(i)) / 30);
        p->go = MU_RP_OUT;
        p->cpu = was == 1;
        return 0;
    }
    if (p->go == MU_RP_OUT) {
        const int k = p->t - MU_RP_FOLDS;
        p->t = (u8) (k < 0 ? MU_RP_OPENS + 30 - p->t : k < MU_RP_OPENS ? MU_RP_OPENS - k : 0);
    } else {
        p->t = was != 3 ? MU_RP_OPENS : 0;
    }
    p->go = MU_RP_IN;
    p->cpu = now == 1;
    p->panel = 1;
    p->red = p->note = 0;
    if (was == 1) {   /* its CPU level goes away */
        HSD_JObj* j = NULL;
        lb_80011E24(mnCharSel_804D6CC0, &j, d->slidername_joint, -1);
        HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF, 50.0f);
        d->slideranim_timer = 10;
    }
    d->p_kind_prev = 3;
    sfxForward();
    if (p->t == MU_RP_OPENS) {
        lbAudioAx_800237A8(0xB9, 0x7F, 0x40);
    }
    return 0;
}

/* The door has been drawn: what has to wait for its motion does. */
static void mu_rp_changed(int i)
{
    if (!mu_rp_moves(i)) {
        return;
    }
    mu_rp_door_set(i);
    if (mu_rp[i].go == MU_RP_IN && mu_rp[i].panel) {
        mu_rp_panel(i, 0);
    } else if (mu_rp[i].go == MU_RP_OUT && !mu_rp[i].cpu && gmMainLib_GetGameRules()->handicap == 0) {
        /* A player had no CPU level: vanilla's shutting door takes one away all the same (only a CPU's shuts there). */
        HSD_JObj* j = NULL;
        lb_80011E24(mnCharSel_804D6CC0, &j, mnCharSel_803F0DFC.doors[i].slidername_joint, -1);
        HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF, 60.0f);
        HSD_JObjAnimAll(j);
        HSD_ForeachAnim(j, JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjStopAnim, AOBJ_ARG_AOV, 0, 0);
        mnCharSel_803F0DFC.doors[i].slideranim_timer = 0;
    }
    if (!mu_rp_there(i)) {
        mnCharSel_8025D1C4(i, 0);   /* (its stars) */
    }
}

/* ---- the doors on their way in or out ---- */

/* Drawn again, folded: the door's own parts, which mu_ps_place has put out of the way meanwhile. */
static void mu_rp_draw_folding(HSD_GObj* gobj, intptr_t pass)
{
    static const u8 joints[4][8] = {
        { 0x29, 0x2E, 0x33, 0x38, 0x3D, 0x85, 0xA5, 0 }, { 0x2A, 0x2F, 0x34, 0x39, 0x43, 0x8D, 0xA7, 0 },
        { 0x2B, 0x30, 0x35, 0x3A, 0x49, 0x95, 0xA9, 0 }, { 0x2C, 0x31, 0x36, 0x3B, 0x4F, 0x9D, 0xAB, 0 },
    };
    const u32 flags = HSD_GObj_80390EB8(pass);
    int i, k, n;
    (void) gobj;
    for (i = 0; mu_rp_on && mnCharSel_804D6CF6 != 5 && i < 4; i++) {
        const f32 u = mu_rp_unfolded(i);
        HSD_JObj* plates = NULL;
        HSD_DObj* d;
        Mtx fold, m;
        u32 was[4] = { 0, 0, 0, 0 };
        if (u <= 0.0f || u >= 1.0f || mu_ps_off[i] < MU_PS_AWAY * 0.5f) {
            continue;
        }
        PSMTXIdentity(fold);
        fold[1][1] = u;
        fold[1][3] = MU_PS_Y * (1.0f - u);
        PSMTXConcat(HSD_CObjGetViewingMtxPtrDirect(HSD_CObjGetCurrent()), fold, m);
        /* the name plates are one joint's four parts, and stay in place */
        lb_80011E24(mnCharSel_804D6CC0, &plates, 0x55, -1);
        for (n = 0, d = plates != NULL ? HSD_JObjGetDObj(plates) : NULL; d != NULL && n < 4; n++, d = d->next) {
            was[n] = d->flags;
            if (n == i) {
                HSD_DObjClearFlags(d, DOBJ_HIDDEN);
            } else {
                HSD_DObjSetFlags(d, DOBJ_HIDDEN);
            }
        }
        if (plates != NULL) {
            HSD_JObjDispAll(plates, m, flags, 0);
        }
        for (n = 0, d = plates != NULL ? HSD_JObjGetDObj(plates) : NULL; d != NULL && n < 4; n++, d = d->next) {
            d->flags = was[n];
        }
        fold[0][3] = -MU_PS_AWAY;
        PSMTXConcat(HSD_CObjGetViewingMtxPtrDirect(HSD_CObjGetCurrent()), fold, m);
        for (k = 0; joints[i][k] != 0; k++) {
            HSD_JObj* j = NULL;
            lb_80011E24(mnCharSel_804D6CC0, &j, joints[i][k], -1);
            if (j != NULL) {
                HSD_JObjDispAll(j, m, flags, 0);
            }
        }
    }
}

static void mu_rp_name(int i)   /* the shutters pass over it */
{
    const MuRpPort* p = &mu_rp[i];
    const f32 a = p->go == MU_RP_IN ? mu_rp_span(p->t, 28, 34) : p->go == MU_RP_OUT ? 1.0f - mu_rp_span(p->t, 7, 13) : 1.0f;
    const u8 v = (u8) (255.0f * a + 0.5f);
    HSD_Text* t = mnCharSel_803F0E8C[i].data != NULL ? mnCharSel_803F0E8C[i].data->text : NULL;
    if (t != NULL && (v != 255 || mu_rp_name_a[i] != 255)) {
        t->text_color.a = v;
        t->active_color.a = v;
    }
    mu_rp_name_a[i] = v;
}

/* The word port i's sign should have. */
static int mu_rp_wants(int i, int over, u32 clock)
{
    const MuRpPort* p = &mu_rp[i];
    if (p->go == MU_RP_IN) {
        return p->t >= 34 ? MU_PS_NONE : p->cpu ? MU_PS_CPU : MU_PS_JOINED;
    }
    if (p->go == MU_RP_OUT && p->t < 48) {
        return p->t < 4 || p->cpu ? MU_PS_NONE : MU_PS_LEFT;
    }
    if (mu_ps_asked(i)) {
        return MU_PS_ICON;
    }
    return mu_ps_free(i) ? mu_ps_says(i, over, clock) : MU_PS_NONE;
}

static void mu_rp_sign(int i, int over, u32 clock)
{
    MuRpPort* p = &mu_rp[i];
    MuPsSign* s = &mu_ps_sign[i];
    const int vacant = i < mu_lobby.ports && mnCharSel_803F0DFC.doors[i].p_kind == 3;
    const int want = mu_ps_words_ok || !vacant ? mu_rp_wants(i, over, clock) : MU_PS_PRESS;
    f32 fast = 1.0f;
    MuPsLook k;
    memset(&k, 0, sizeof k);
    if (p->go == MU_RP_REST && !vacant) {
        mu_ps_sign_set(s, MU_PS_NONE);
        s->rate = 1.0f;
        s->glow = 0.0f;
        mu_ps_sign_hide(s);
        return;
    }
    k.go = p->go;
    k.cpu = p->go != MU_RP_REST && p->cpu;
    k.alpha = 1.0f;
    k.dim = 1.0f;
    if (p->go == MU_RP_IN) {
        k.stand = mu_rp_smooth(mu_rp_span(p->t, 0, 14));
        k.alpha = 1.0f - mu_rp_span(p->t, 10, 22);
        fast = 14.0f;
    } else if (p->go == MU_RP_OUT) {
        k.stand = 1.0f - mu_rp_smooth(mu_rp_span(p->t, 32, 48));
        k.alpha = mu_rp_span(p->t, 26, 33);
        fast = 14.0f - 13.0f * mu_rp_smooth(mu_rp_span(p->t, 26, 56));
    } else if (mu_ps_asked(i)) {
        k.dim = 0.8f;
        fast = 3.0f;
    } else if (want == MU_PS_NONE) {
        k.alpha = 0.0f;   /* nothing to do with it: nobody to ask, and no CPU of theirs to add */
    }
    k.size = 1.0f + 0.42f * k.stand;
    if (p->red != 0) {
        k.red = (f32) p->red / (f32) MU_RP_RED;
        p->red--;
        s->rate = -6.0f * k.red;   /* it jerks back */
    }
    s->rate += (fast - s->rate) * 0.2f;
    mu_ps_sign_turn(s, want);
    s->glow += ((over ? 0.5f + 0.5f * sinf((f32) mu_ps_clock / 8.0f) : 0.0f) - s->glow) * 0.25f;
    mu_ps_sign_draw(i, &k);
}

/* ---- somebody asked to a port: their icon turns in where the word was, their name under it; and their no ---- */

static void mu_rp_icon(int i)
{
    const MuPsSign* s = &mu_ps_sign[i];
    if (mu_rp_on && s->word == MU_PS_ICON && mu_rp[i].who >= 0) {
        const f32 h = 18.0f * mu_ps_sign_flip(s);
        mu_ct_icon_in(mu_rp[i].who, MU_IW_CX(i) - 18.0f, 354.0f - h, 36.0f, 2.0f * h, 1.0f);
    }
}

static int mu_rp_note(int i)
{
    return mu_rp[i].note != 0 && mu_ps_free(i) && !mu_cp_on(i) ? mu_rp[i].note : 0;
}

/* What its texts say, for writing them again only when that changes. */
static int mu_rp_said(int i, char* out, int size)
{
    const int note = mu_rp_note(i);
    return snprintf(out, (size_t) size, "%d,%d,%s|", mu_rp[i].wait, note < 15 ? note : 15, note != 0 ? mu_rp[i].no : "");
}

static void mu_rp_write(int i, f32 x, const char* dots)
{
    const MuRpPort* p = &mu_rp[i];
    const int note = mu_rp_note(i);
    int h;
    if (mu_ps_asked(i)) {
        const f32 a = mu_rp_span(p->wait, 5, 13);
        GXColor c = mu_ct_white, g = mu_ct_gold;
        c.a = g.a = (u8) (255.0f * a);
        mu_iw_put(MU_IX_WHO, x, 396.0f, mu_lobby.port[i].asked_name, &c);
        mu_iw_put(MU_IX_WAIT, x, 416.0f, dots, &g);
        for (h = 0; h < 4 && !mu_iw_open; h++) {
            if (mu_iw_over[h] == i + 1) {
                mu_iw_put(MU_IX_KEY, x, 436.0f, "A - Cancel", &mu_ct_gold);
                break;
            }
        }
    } else if (note != 0) {
        GXColor c = mu_ct_red;
        char s[40];
        c.a = (u8) (note < 15 ? 17 * note : 255);
        snprintf(s, sizeof s, "%s said no", p->no);
        mu_iw_put(MU_IX_WAIT, x, 398.0f, s, &c);
    }
}

/* Each frame, after the doors' own. */
static void mu_rp_frame(HSD_GObj* gobj)
{
    const u32 clock = mu_ps_clock % (MU_PS_HOLD_PRESS + MU_PS_HOLD_OTHER);
    int over[4] = { 0, 0, 0, 0 };
    int i;
    (void) gobj;
    if (!mu_rp_on || mnCharSel_804D6CF6 == 5) {
        return;
    }
    if (!mu_lobby_have) {   /* the lobby went: the select carries on as vanilla's */
        for (i = 0; i < 4; i++) {
            mu_rp[i].go = MU_RP_REST;
            mu_rp_name(i);
            mu_ps_sign_hide(&mu_ps_sign[i]);
        }
        mu_lobby.ports = 0;   /* (every door there again) */
        mu_ps_place_all();
        mu_rp_on = 0;
        return;
    }
    for (i = 0; i < 4; i++) {
        const int k = mu_ps_over(mnCharSel_804A0BC0[i]);
        if (k >= 0) {
            over[k] = 1;
        }
        if (mu_iw_over[i] != 0) {
            over[mu_iw_over[i] - 1] = 1;
        }
        mu_ps_new[i] = 0;
    }
    for (i = 0; i < 4; i++) {
        MuRpPort* p = &mu_rp[i];
        const int asked = mu_ps_asked(i), no = i < mu_lobby.ports && mu_lobby.port[i].asked == 2;
        if (p->go == MU_RP_IN) {
            if (p->t < MU_RP_OPENS && p->t + 1 == MU_RP_OPENS) {
                p->t++;
                mu_rp_door_set(i);
                mnCharSel_8025D1C4(i, 2);
                lbAudioAx_800237A8(0xB9, 0x7F, 0x40);
            } else {
                p->t++;
            }
            if (p->t >= MU_RP_OPENS + 30 && p->panel) {
                p->panel = 0;
                mu_rp_panel(i, 1);
            }
            if (p->t >= MU_RP_IN_END) {
                p->go = MU_RP_REST;
            }
        } else if (p->go == MU_RP_OUT) {
            p->t++;
            if (p->t == 30) {   /* shut: its player's picture goes */
                mnCharSel_8025D5AC(i, 0, 1);
            }
            if (p->t >= MU_RP_OUT_END) {
                p->go = MU_RP_REST;
                if (mnCharSel_803F0DFC.doors[i].p_kind == 3) {
                    mnCharSel_8025DB34((u8) i);   /* and the door's colour, unseen */
                }
            }
        }
        if (asked) {
            if (!p->asked) {
                p->wait = 0;
            }
            p->who = mu_lobby.port[i].asked_character;
            p->wait = (u8) (p->wait < 13 ? p->wait + 1 : 13);
            p->note = 0;
        } else {
            p->wait = 0;
            if (no && p->asked && p->go == MU_RP_REST) {
                p->red = MU_RP_RED;
                p->note = MU_RP_NOTE;
                memcpy(p->no, mu_lobby.port[i].asked_name, sizeof p->no);
                p->no[sizeof p->no - 1] = 0;
                lbAudioAx_80024030(3);
            } else if (p->note != 0) {
                p->note--;
            }
        }
        p->asked = (u8) asked;
        mu_rp_name(i);
    }
    mu_ps_place_all();
    for (i = 0; i < 4; i++) {
        mu_rp_sign(i, over[i], clock);
    }
    mu_ps_clock++;
}

/* ---- the hands ---- */

static int mu_rp_owner(void)   /* may this PC's player put CPUs on ports (Close ports by)? */
{
    return mu_lobby.is_owner || mu_lobby.room_ports_by == 1;
}

/* What the room wants of a door, where this select has its own way. 1 when that was it. */
static int mu_rp_room_door(int i, const MuLobbyDoor* want, const MuLobbyDoor* now)
{
    if (want->kind == 3) {
        mu_ps_close(i);
        return 1;
    }
    if (want->kind == 0 && now->kind != 0 && want->character < 0 && mu_lobby_guest(i) && !mu_ir_on) {
        if (HSD_PadCopyStatus[i].err != 0) {
            mu_ps_due[i] = 1;
            return 0;
        }
        /* a guest comes in with the hand at the door and the coin in it */
        mu_ps_due[i] = 0;
        mu_ps_freed(i);
        mu_ps_seat(i, 0);
        mu_ps_deal(i);
        mu_ps_new[i] = 1;
        mnCharSel_8025DB34((u8) i);
        mnCharSel_8025D5AC(i, 0, 1);
        mu_lobby_tag_rev = mu_lobby.rev - 1;   /* (the door without a pick has just dropped its name) */
        return 1;
    }
    return 0;
}

/* Before vanilla's hand: 1 when this frame of it is done. */
static int mu_rp_cursor(struct CSSCursorData* c, HSD_JObj* jobj)
{
    const int i = c->x4;
    const u32 trigger = HSD_PadCopyStatus[i].trigger;
    const int busy = mu_lobby.phase == 1 || mu_lobby_set_waiting();
    int k;
    mu_iw_over[i] = 0;
    if (HSD_PadCopyStatus[i].err != 0) {   /* another PC's player, or this one's controller is out: no hand, and the
                                            * port stays the room's */
        if (c->x5 != 3) {
            mu_ps_rest(c, jobj);
            c->xC = 15.0f * (f32) i - 31.0f;
            c->x10 = -2.5f;
        }
        return 1;
    }
    if (mnCharSel_803F0E8C[i].data->state != 0) {
        return 0;
    }
    if (c->x10 >= 0.2f) {
        mu_ps_fresh[i] = 0;
    }
    if ((trigger & HSD_PAD_B) && c->x5 == 1 && c->x6 < 4) {
        if (c->x6 != i && mnCharSel_804D6CB0->vs.start.players[c->x6].ckind == ChKind_None) {   /* a CPU not placed yet */
            mu_ps_close(c->x6);
            sfxBack();
            return 1;
        }
        if (c->x6 == i && mu_lobby_guest(i) && mu_lobby_start_wait[i] == 0) {   /* a guest, the coin in hand: out */
            mu_lobby_seat(i, 6, 0);   /* MU_LOBBY_SEAT_GUEST_OUT */
            mu_lobby_start_wait[i] = 20;
            sfxBack();
            return 1;
        }
    }
    if (c->x5 == 1 || c->x5 == 3 || c->x10 >= 0.2f ||
        !(trigger & (i == mu_lobby.hand_port && mu_lobby.local_port < 0 ? HSD_PAD_A | HSD_PAD_START : HSD_PAD_A)))
    {
        for (k = 0; k < 4; k++) {
            if (mu_ps_asked(k) && c->x5 != 1 && c->x5 != 3 && c->x10 < 0.2f && mu_ps_on_door(c, k)) {
                mu_iw_over[i] = (u8) (k + 1);
            }
        }
        return 0;
    }
    for (k = 0; k < 4; k++) {
        if (mu_ps_asked(k) && mu_ps_on_door(c, k)) {
            MuEventRoomInfo q;
            mu_iw_fill(&q);
            q.port = k;
            mu_event_room(MU_ER_UNASK, &q);
            sfxBack();
            return 1;
        }
    }
    k = mu_ps_over(c);
    if (k < 0) {
        return 0;
    }
    if (busy || mu_lobby_start_wait[i] != 0) {
        lbAudioAx_80024030(3);
    } else if (i == mu_lobby.hand_port && mu_lobby.local_port < 0) {   /* without a port: this one */
        mu_lobby_seat(k, 0, 0);
        mu_lobby_start_wait[i] = 20;
    } else if (!mu_ps_net && !mu_rp_owner()) {
        lbAudioAx_80024030(3);
    } else {
        mu_iw_press(c, k);
    }
    return 1;
}

/* This hand's player has no port: over the icons vanilla opens the door for them, and the room shuts it again. */
static int mu_rp_portless(int i)
{
    return mu_rp_on && mnCharSel_803F0DFC.doors[i].p_kind == 3;
}

/* A on somebody else's name tag. 1 when it was one. */
static int mu_rp_not_theirs(const struct CSSCursorData* c)
{
    int i;
    for (i = 0; mu_rp_on && i < 4; i++) {
        HSD_JObj* j = NULL;
        Point3d v;
        if (i == c->x4 || CSS_LOOK(mnCharSel_803F0DFC.doors[i].p_kind) != 0 || mu_rp_moves(i)) {
            continue;
        }
        lb_80011E24(mnCharSel_804D6CC0, &j, mnCharSel_803F0E8C[i].name_jointl, -1);
        if (j == NULL) {
            continue;
        }
        lb_8000B1CC(j, NULL, &v);
        if (c->xC > v.x - 4.7f && c->xC < v.x + 5.2f && c->x10 < v.y + 2.0f && c->x10 > v.y - 1.0f) {
            lbAudioAx_80024030(3);
            return 1;
        }
    }
    return 0;
}

/* ---- a profile put on a port: its fighter and costume, and its tag (the colour comes by itself: mu_door_color) ---- */

static void mu_rp_wear_pick(int i, const MuLobbyPortInfo* w)
{
    CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
    struct CSSCharModel* m = mnCharSel_804A0BD0[i];
    const int icon = mu_lobby_icon_of(w->wear_character);
    int n, h;
    if (icon >= CSS_NONE || !gm_IsCKindUnlocked(w->wear_character)) {
        return;
    }
    for (h = 0; h < 4; h++) {
        struct CSSCursorData* c = mnCharSel_804A0BC0[h];
        if (c->x5 == 1 && c->x6 == i) {
            c->x5 = 2;
        }
    }
    mu_ps_fresh[i] = 0;
    d->sel_icon = d->sel_icon_prev = (u8) icon;
    d->costume = w->wear_costume;
    n = gm_GetNumCostumesForCKind(icons[icon].char_kind);
    for (h = 0; h < n && isDuplicateCostumeExact(i); h++) {
        d->costume = (u8) ((d->costume + 1) % n);
    }
    mnCharSel_804D6CB0->vs.start.players[i].ckind = w->wear_character;
    m->x5 = 0;
    m->x8 = 3.4f + icons[icon].bound_l;   /* (the coin slides there by itself, as when a hand is quick: fn_80262648) */
    m->xC = -3.0f + icons[icon].bound_u;
    mnCharSel_8025DB34((u8) i);
    lbAudioAx_800237A8(0xB8, 0x7F, 0x40);
}

static void mu_rp_wear_tag(int i, const char* tag)
{
    PlayerInitData* p = &mnCharSel_804D6CB0->vs.start.players[i];
    CSSTagData* t = mnCharSel_803F0E8C[i].data;
    int n = 0x78, k;
    if (tag[0] != 0) {
        for (k = 0; k < 0x78 && GetNameText(k) != NULL; k++) {
            if (strcmp(GetNameText(k), tag) == 0) {
                n = k;
                break;
            }
        }
    }
    for (k = 0; k < 4 && n != 0x78; k++) {   /* another port has it: the door shows the profile's name */
        if (k != i && ((mnCharSel_803F0DFC.doors[k].p_kind == 0 && mnCharSel_804D6CB0->vs.start.players[k].nametag == n) ||
                       (k < mu_lobby.ports && mu_lobby.port[k].kind == 1 && strcmp(mu_lobby.port[k].tag, tag) == 0)))
        {
            n = 0x78;
        }
    }
    if (p->nametag == n && t->use_tag == (n != 0x78)) {
        return;
    }
    p->nametag = (u8) n;
    t->use_tag = n != 0x78;
    if (n != 0x78) {
        HSD_SisLib_803A70A0(t->text, 0, GetNameText(n));
        t->text->default_kerning = 0;
        t->text->hidden = 0;
    } else {
        mnCharSel_8025DB34((u8) i);
    }
}

static void mu_rp_wear(void)
{
    int i;
    for (i = 0; i < 4 && i < mu_lobby.ports; i++) {
        const MuLobbyPortInfo* w = &mu_lobby.port[i];
        const int who = w->local >= 2 && w->local <= 4 ? w->local : 0;
        if (w->wear == 0 || w->kind != 1 || mnCharSel_803F0DFC.doors[i].p_kind != 0 || w->wear == mu_rp_wore[who] ||
            !(who != 0 ? mu_lobby_guest(i) : i == mu_lobby.local_port))
        {
            continue;
        }
        /* not while they are in the match, coming in, in their name list, or still in the profile maker */
        if (mu_lobby.phase == 1 || mu_lobby.playing || mu_rp_moves(i) || mu_lobby.profile_port == i ||
            mnCharSel_803F0E8C[i].data->state != 0)
        {
            continue;
        }
        mu_rp_wore[who] = w->wear;
        if (w->wear_pick && w->wear_character >= 0 && !mu_ir_on) {
            mu_rp_wear_pick(i, w);
        }
        mu_rp_wear_tag(i, w->wear_tag);
    }
}

/* The profile maker's tags go to and from the save (mu_lobby_tags_frame); one it added is in the lists here at once. */
static void mu_rp_tags(void)
{
    int n, i;
    mu_lobby_tags_frame();
    for (n = 0; n < 0x78 && GetNameText(n) != NULL; n++) {
    }
    if (n + 1 <= mnCharSel_804D6CF8) {
        return;
    }
    mnCharSel_804D6CF8 = (u8) (n + 1);
    for (i = 0; i < 4; i++) {
        if (mnCharSel_803F0E8C[i].data != NULL) {
            mnCharSel_803F0E8C[i].data->next_tag = (u8) (n + 1);
        }
    }
}

/* Each frame of the room's select, before its doors are looked at. */
static void mu_rp_room_frame(void)
{
    int i;
    if (!mu_rp_on) {
        return;
    }
    /* The view's ports change source when this game's player leaves the room's match for the room itself, or the room's
     * comes back: who was there all along doesn't come in again. */
    if (mu_lobby.playing != mu_rp_was_playing || mu_lobby.phase != mu_rp_was_phase || mu_lobby.phase != 0) {
        mu_rp_quiet = mu_rp_quiet < 3 ? 3 : mu_rp_quiet;
    } else if (mu_rp_quiet != 0) {
        mu_rp_quiet--;
    }
    mu_rp_was_playing = mu_lobby.playing;
    mu_rp_was_phase = mu_lobby.phase;
    for (i = 0; i < 4; i++) {
        const CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
        if (mu_ir_on) {
            mu_ps_due[i] = 0;   /* Ironman: no fighter to pick, no coin to hand out */
        }
        if (!mu_ps_due[i] || !mu_lobby_guest(i) || d->p_kind != 0 || HSD_PadCopyStatus[i].err != 0) {
            continue;
        }
        mu_ps_due[i] = 0;
        if (d->sel_icon >= CSS_NONE && mnCharSel_804A0BD0[i]->x5 == 0 && mnCharSel_804A0BC0[i]->x5 != 1) {
            mu_ps_deal(i);
        }
    }
    mu_rp_wear();
}

/* The room's select starts, or comes back from another screen over it: the signs, and who is there already. */
static void mu_rp_make(void)
{
    HSD_GObj* gobj;
    int i;
    if (mu_ps_on || !mu_lobby_on) {
        return;
    }
    memset(mu_rp, 0, sizeof mu_rp);
    memset(mu_ps_sign, 0, sizeof mu_ps_sign);
    for (i = 0; i < 4; i++) {
        mu_ps_off[i] = mu_ps_mid[i] = 0.0f;
        mu_ps_fresh[i] = mu_ps_new[i] = mu_ps_due[i] = 0;
        mu_iw_wait[i] = mu_iw_over[i] = mu_iw_sent[i] = 0;
        mu_rp_name_a[i] = 255;
    }
    mu_ps_max = mu_ps_cpus = 4;
    mu_ps_cut = 0.0f;
    mu_ps_based = 0;
    mu_ps_clock = 0;
    mu_ps_net = mu_iw_open = 0;
    mu_rp_quiet = 8;
    mu_rp_was_playing = mu_lobby.playing;
    mu_rp_was_phase = mu_lobby.phase;
    mu_ps_load_signs();
    for (i = 0; i < 4; i++) {
        mu_ps_sign_set(&mu_ps_sign[i], MU_PS_NONE);
    }
    gobj = GObj_Create(4, 5, 0x80);
    GObj_SetupGXLink(gobj, mu_rp_draw_folding, 1, 0x80);
    gobj = GObj_Create(4, 5, 0x80);
    HSD_GObj_SetupProc(gobj, mu_rp_frame, 5);
    mu_iw_loaded = 1;
    mu_rp_on = 1;
}
