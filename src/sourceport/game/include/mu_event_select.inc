/* A Training CE event's select with a lobby's players (docs/training-ce-multiplayer-2026-12-22.md, "Online"). Included by
 * mu_press_start.inc.
 *
 * While a lobby is open, A on a free port's sign opens a window of the lobby's players (and the CPU, where the event takes
 * one). Asking somebody makes the event's room: this select becomes the room's where it stands, its doors and its players
 * kept in step by mncharsel.c's mu_lobby_css_* as a VS room's are. The asked player's icon and name stand in the port until
 * they answer; A there takes it back. A VS room's select (mu_room_ports.inc) uses the same window for its ports, and its
 * frame for the two rows A on a player's own name tag opens, Tag and Profile. Both show the ports this PC's guests are
 * choosing between (the host asks them: MuLobbyView::choose_port).
 * SPDX-License-Identifier: GPL-2.0-or-later */

#define MU_IW_W 226.0f
#define MU_IW_ROWS 6          /* shown at once */
#define MU_IW_MAX 48
#define MU_IW_CX(i) MU_CT_CX(i)
enum { MU_IX_TITLE, MU_IX_SIDE, MU_IX_NAME, MU_IX_PLACE, MU_IX_FOOT,   /* the window's */
       MU_IX_ROW,                                                       /* Tag, Profile */
       MU_IX_WHO, MU_IX_WAIT, MU_IX_KEY, MU_IX_NO,                      /* the ports' */
       MU_IX_ONE, MU_IX_TWO, MU_IX_MANY, MU_IX_TAKE, MU_IX_N };         /* who chooses a port, by how many; its keys */
static const struct { f32 sx, sy, w; u8 align; } mu_iw_kinds[MU_IX_N] = {
    { 0.42f, 0.46f, 100.0f, 0 }, { 0.38f, 0.42f, 100.0f, 2 }, { 0.52f, 0.56f, 60.0f, 0 }, { 0.38f, 0.42f, 84.0f, 2 },
    { 0.38f, 0.42f, 204.0f, 1 }, { 0.48f, 0.52f, 102.0f, 0 }, { 0.62f, 0.66f, 110.0f, 1 }, { 0.46f, 0.50f, 110.0f, 1 }, { 0.42f, 0.46f, 110.0f, 1 },
    { 0.42f, 0.46f, 110.0f, 1 }, { 0.56f, 0.60f, 120.0f, 1 }, { 0.42f, 0.44f, 120.0f, 1 }, { 0.34f, 0.34f, 120.0f, 1 },
    { 0.36f, 0.42f, 120.0f, 1 },
};
static u8 mu_iw_tag;                     /* the open window is Tag / Profile's, for its own hand alone */
static u8 mu_iw_loaded, mu_iw_closing, mu_iw_t, mu_iw_pad, mu_iw_door, mu_iw_hold, mu_iw_dirty, mu_iw_said, mu_iw_warm;
static s8 mu_iw_last;
static int mu_iw_sel, mu_iw_top, mu_iw_n, mu_iw_cpu;
static u32 mu_iw_clock;
static MuEventRoomInfo mu_iw_row[MU_IW_MAX];
static char mu_iw_leaves[25];            /* the room asking takes this player out of */
static HSD_Text* mu_iw_carrier;          /* its draw is the window's */
static HSD_Text* mu_iw_icons;            /* the asked players' icons, under the hands */
static HSD_Text* mu_iw_text[MU_IX_N];
static u8 mu_iw_over[4];                 /* a hand is on this asked port */
static u8 mu_iw_wait[4];                 /* frames somebody has been asked to it */
static char mu_iw_says[512];             /* what the ports' texts say */
static u8 mu_ps_due[4];                  /* this PC's port still has to get its hand and coin */
static u8 mu_iw_sent[4];                 /* frames the question to this port has been on its way */

/* mu_room_ports.inc */
static int mu_rp_room_door(int i, const MuLobbyDoor* want, const MuLobbyDoor* now);
static void mu_rp_icon(int i);
static int mu_rp_said(int i, char* out, int size);
static void mu_rp_write(int i, f32 x, const char* dots);

static void mu_iw_fill(MuEventRoomInfo* q)
{
    const int code = mu_tmce_ev_code();
    memset(q, 0, sizeof *q);
    q->page = mu_rp_on ? -1 : code / 100;   /* (-1: the VS room this player is in) */
    q->event = mu_rp_on ? 0 : code % 100;
    q->opener = mnCharSel_804D6CF0;
}

static int mu_ps_room(void)
{
    return (mu_ps_on || mu_rp_on) && mu_lobby_on && mu_lobby_have;
}

static int mu_lobby_event_select(void)
{
    MuLobbyInfo info;
    return mu_ps_on && mu_lobby_info(&info) && info.event == mu_tmce_ev_code();
}

static int mu_ps_asked(int i)
{
    return mu_ps_room() && i < mu_lobby.ports && mu_lobby.port[i].kind == 0 && mu_lobby.port[i].asked == 1;
}

/* ---- the room's doors ---- */

static void mu_ps_room_places(const MuLobbyInfo* r)
{
    mnCharSel_804D6CF0 = (s8) mu_lobby_event_opener(r);
    if (mu_ps_max == 2) {
        mu_ps_partner = mnCharSel_804D6CF0 == 0;
    }
    if (r->own_port >= 0 && r->own_port < 4) {
        mnCharSel_804D6CB0->unk_0x0 = (u8) (r->own_port + 1);   /* whose pick this PC remembers (gm_801B0730) */
    }
}

/* The select begins, and it is a room's: its ports, before the doors are made. */
static void mu_ps_room_screen(PlayerInitData* p)
{
    MuLobbyInfo r;
    int i;
    mu_ps_net = mu_iw_open = 0;
    for (i = 0; i < 4; i++) {
        mu_ps_due[i] = 1;
        mu_iw_wait[i] = mu_iw_over[i] = mu_iw_sent[i] = 0;
    }
    if (!mu_lobby_event_select() || !mu_lobby_info(&r)) {
        return;
    }
    mu_ps_room_places(&r);
    for (i = 0; i < 4; i++) {
        const MuLobbyPortInfo* port = &r.port[i];
        const int in = i < r.ports && mu_ps_usable(i) && (port->kind == 1 || port->kind == 2);   /* (sitting out: mu_lobby_css_frame) */
        p[i].slot_type = !in ? 3 : port->kind == 2 ? 1 : 0;
        p[i].ckind = in && port->character >= 0 && port->character < CKind_Playable_Count ? port->character : ChKind_None;
        p[i].color = in ? port->costume : 0;
        p[i].nametag = 0x78;
        if (in && port->kind == 2) {
            p[i].cpu_level = port->cpu_level != 0 ? port->cpu_level : 9;
        }
    }
}

/* What the room wants of a door, in this select's way. 1 when that was it (else as a VS room's: mu_lobby_apply_door). */
static int mu_ps_room_door(int i, const MuLobbyDoor* want, const MuLobbyDoor* now)
{
    if (mu_rp_on) {
        return mu_rp_room_door(i, want, now);
    }
    if (!mu_ps_on) {
        return 0;
    }
    if (want->kind == 3) {
        mu_ps_close(i);
        return 1;
    }
    if (want->kind == 0 && now->kind != 0 && want->character < 0 && mu_lobby_ours(i) && HSD_PadCopyStatus[i].err == 0) {
        mu_ps_join(i);
        mu_ps_due[i] = 0;
        return 1;
    }
    return 0;
}

static int mu_ps_room_cursor(struct CSSCursorData* c, HSD_JObj* jobj)
{
    const int i = c->x4;
    const u32 trigger = HSD_PadCopyStatus[i].trigger;
    const int kind = mnCharSel_803F0DFC.doors[i].p_kind;
    int k;
    mu_iw_over[i] = 0;
    if (HSD_PadCopyStatus[i].err != 0) {   /* another PC's player, or this one's controller is out: no hand */
        if (c->x5 != 3) {
            mu_ps_rest(c, jobj);
        }
        return 1;
    }
    if (kind != 0) {   /* in the room without a port, or sitting out: START takes one */
        if ((trigger & HSD_PAD_START) && mu_lobby.phase == 0 && mu_lobby_start_wait[i] == 0) {
            mu_lobby_seat(i, 0, 0);
            mu_lobby_start_wait[i] = 20;
        }
        if (kind == 3) {
            if (c->x5 != 3) {
                mu_ps_rest(c, jobj);
            }
            return 1;
        }
    }
    if (mnCharSel_803F0E8C[i].data->state != 0) {
        return 0;
    }
    if (c->x10 >= 0.2f) {
        mu_ps_fresh[i] = 0;
    }
    if ((trigger & HSD_PAD_B) && c->x5 == 1 && c->x6 < 4 && c->x6 != i &&
        mnCharSel_804D6CB0->vs.start.players[c->x6].ckind == ChKind_None)
    {   /* a CPU not placed yet */
        mu_ps_close(c->x6);
        sfxBack();
        return 1;
    }
    for (k = 0; k < 4; k++) {
        const int over = mu_ps_on_door(c, k);
        if (mu_ps_asked(k) && c->x5 != 1 && c->x5 != 3 && c->x10 < 0.2f && over) {
            mu_iw_over[i] = (u8) (k + 1);
            if (trigger & HSD_PAD_A) {
                MuEventRoomInfo q;
                mu_iw_fill(&q);
                q.port = k;
                mu_event_room(MU_ER_UNASK, &q);
                sfxBack();
                return 1;
            }
        }
    }
    k = (trigger & HSD_PAD_A) && mu_lobby.phase != 1 ? mu_ps_over(c) : -1;
    if (k >= 0) {
        mu_iw_press(c, k);
        return 1;
    }
    return 0;
}

/* Each frame of a room's select, before its doors are looked at. */
static void mu_ps_room_frame(void)
{
    int i;
    mu_ps_room_places(&mu_lobby);
    for (i = 0; i < 4; i++) {
        const CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
        if (!mu_ps_due[i] || d->p_kind != 0 || !mu_lobby_ours(i) || HSD_PadCopyStatus[i].err != 0) {
            continue;
        }
        mu_ps_due[i] = 0;
        if (d->sel_icon >= CSS_NONE && mnCharSel_804A0BD0[i]->x5 == 0 && mnCharSel_804A0BC0[i]->x5 != 1) {
            mu_ps_deal(i);
            mu_ps_hide_pick(i);
        }
    }
}

/* The room somebody was asked into is there: this select is its from now on. */
static void mu_ps_room_look(void)
{
    MuLobbyInfo info;
    MuLobbyDoor mine;
    const int was = mnCharSel_804D6CF0;
    int i, own;
    if (!mu_ps_on || mu_lobby_on || mnCharSel_804D6CF6 != 0 || !mu_ps_net || !mu_lobby_info(&info) ||
        info.event != mu_tmce_ev_code())
    {
        return;
    }
    mine = mu_lobby_door_now(was);
    mu_practice_into_room();
    mu_lobby_css_enter();
    if (!mu_lobby_on) {
        return;
    }
    own = mu_lobby.local_port;
    if (own >= 0 && own < 4 && own != was) {   /* a room of two has ports 1 and 2 */
        CSSDoor* d = &mnCharSel_803F0DFC.doors[was];
        mu_ps_let_go(was);
        mu_ps_freed(was);
        mu_ps_rest(mnCharSel_804A0BC0[was], GET_JOBJ(mnCharSel_804A0BC0[was]->gobj));
        mu_ps_seat(was, 3);
        d->p_kind_prev = 3;
        d->sel_icon = d->sel_icon_prev = CSS_NONE;
        d->dooranim_timer = 0;
        mu_ps_room_places(&mu_lobby);
        mine.kind = 0;
        mu_lobby_apply_door(own, &mine);
        mnCharSel_804A0BC0[own]->xC = mu_ps_x(own);
        mnCharSel_804A0BC0[own]->x10 = -2.5f;
    }
    for (i = 0; i < 4; i++) {
        mu_lobby_shown[i] = mu_lobby_door_now(i);
        mu_ps_due[i] = i == own && mine.character < 0;
        if (mu_lobby_ours(i) && mu_lobby_shown[i].kind == 0) {   /* the room doesn't know their pick yet */
            mu_lobby_shown[i].character = -1;
        }
    }
    lbAudioAx_80024030(1);
}

/* ---- a guest's START: which port? ----
 * A box round the sign of the port they look at, in the port's colour, sliding from one to the next. Guests on one port
 * share its box. */

static const f32 mu_cp_edge[4][3] = { { 1.0f, 0.25f, 0.25f }, { 0.35f, 0.65f, 1.0f }, { 1.0f, 0.8f, 0.1f }, { 0.27f, 0.86f, 0.4f } };
static struct { s8 port; u8 shut, u; f32 x; f32 c[3]; } mu_cp[4];   /* by controller; u: 0 none, 8 open */

static int mu_cp_on(int i)
{
    int k;
    for (k = 0; k < 4; k++) {
        if (mu_cp[k].u != 0 && !mu_cp[k].shut && mu_cp[k].port == i) {
            return 1;
        }
    }
    return 0;
}

static void mu_cp_frame(void)
{
    int k, q;
    for (k = 0; k < 4; k++) {
        const int want = mu_ps_room() ? mu_lobby.choose_port[k] : -1;
        if (want >= 0 && want < 4) {
            if (mu_cp[k].u == 0) {
                mu_cp[k].x = MU_IW_CX(want);
                memcpy(mu_cp[k].c, mu_cp_edge[want], sizeof mu_cp[k].c);
            }
            mu_cp[k].port = (s8) want;
            mu_cp[k].shut = 0;
        } else {
            mu_cp[k].shut = 1;
        }
        if (mu_cp[k].u == 0 && mu_cp[k].shut) {
            continue;
        }
        mu_cp[k].x += (MU_IW_CX(mu_cp[k].port) - mu_cp[k].x) * 0.35f;
        for (q = 0; q < 3; q++) {
            mu_cp[k].c[q] += (mu_cp_edge[mu_cp[k].port][q] - mu_cp[k].c[q]) * 0.35f;
        }
        mu_cp[k].u = (u8) (mu_cp[k].shut ? mu_cp[k].u - 1 : mu_cp[k].u < 8 ? mu_cp[k].u + 1 : 8);
    }
}

static int mu_cp_home(int k)   /* on its port, not on the way there */
{
    const f32 d = mu_cp[k].x - MU_IW_CX(mu_cp[k].port);
    return !mu_cp[k].shut && mu_cp[k].u >= 6 && d < 12.0f && d > -12.0f;
}

/* How many choose the port k is on, k the at'th of them; 0 when its box isn't home. */
static int mu_cp_share(int k, int* at)
{
    int q, n = 0;
    *at = 0;
    for (q = 0; q < 4 && mu_cp_home(k); q++) {
        if (mu_cp_home(q) && mu_cp[q].port == mu_cp[k].port) {
            *at += q < k;
            n++;
        }
    }
    return n;
}

/* Another's box is round that port already: k's own, opening or shutting there, would only show inside it. */
static int mu_cp_inside(int k)
{
    const f32 d = mu_cp[k].x - MU_IW_CX(mu_cp[k].port);
    int q;
    for (q = 0; q < 4; q++) {
        if (q != k && mu_cp_home(q) && mu_cp[q].port == mu_cp[k].port && !mu_cp_home(k) && d < 12.0f && d > -12.0f) {
            return 1;
        }
    }
    return 0;
}

static void mu_cp_draw(void)
{
    static const f32 us[4] = { 0.0f, 1.0f, 1.0f, 0.0f }, vs[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const f32 pulse = 0.8f + 0.2f * cosf((f32) mu_iw_clock * 3.14159265f / 11.0f);
    int k, x, y, at;
    for (k = 0; k < 4; k++) {
        const f32 h = 84.0f * mu_mode_ease((f32) mu_cp[k].u / 8.0f), c = h < 12.0f ? h : 12.0f;
        const f32 w = 65.0f - mu_ps_cut * 0.5f / MU_CT_PX_X;
        const f32 xs[4] = { mu_cp[k].x - w, mu_cp[k].x - w + c, mu_cp[k].x + w - c, mu_cp[k].x + w };
        const f32 ys[4] = { 350.0f - h, 350.0f - h + c, 350.0f + h - c, 350.0f + h };
        if (h < 4.0f || mu_cp_inside(k) || (mu_cp_share(k, &at) > 1 && at != 0) || !mu_mode_use(MU_MP_PICK)) {
            continue;
        }
        mu_mode_look(MU_ML_BOTH, mu_cp[k].c[0] * pulse, mu_cp[k].c[1] * pulse, mu_cp[k].c[2] * pulse, 1.0f);
        for (y = 0; y < 3; y++) {
            for (x = 0; x < 3; x++) {
                mu_mode_quad(xs[x], ys[y], xs[x + 1], ys[y + 1], us[x], vs[y], us[x + 1], vs[y + 1]);
            }
        }
    }
}

/* ---- the window ---- */

static int mu_iw_all(void)
{
    if (mu_iw_tag) {
        return 2;
    }
    return mu_iw_n + mu_iw_cpu;
}

static void mu_iw_list(void)
{
    MuEventRoomInfo q;
    char was[25];
    int i;
    was[0] = 0;
    if (mu_iw_sel < mu_iw_n) {
        memcpy(was, mu_iw_row[mu_iw_sel].name, sizeof was);
    }
    mu_iw_fill(&q);
    mu_iw_n = mu_event_room(MU_ER_LIST, &q);
    mu_iw_n = mu_iw_n < 0 ? 0 : mu_iw_n > MU_IW_MAX ? MU_IW_MAX : mu_iw_n;
    memcpy(mu_iw_leaves, q.name, sizeof mu_iw_leaves);
    for (i = 0; i < mu_iw_n; i++) {
        mu_iw_fill(&mu_iw_row[i]);
        mu_iw_row[i].row = i;
        if (!mu_event_room(MU_ER_ROW, &mu_iw_row[i])) {
            mu_iw_n = i;
        }
    }
    mu_iw_cpu = mu_ps_room_for_cpu();
    if (was[0] != 0) {   /* the ring stays on its player, wherever they are in the list now */
        for (i = 0; i < mu_iw_n; i++) {
            if (strcmp(mu_iw_row[i].name, was) == 0) {
                mu_iw_sel = i;
                break;
            }
        }
    }
    if (mu_iw_sel >= mu_iw_all()) {
        mu_iw_sel = mu_iw_all() > 0 ? mu_iw_all() - 1 : 0;
    }
    mu_iw_dirty = 1;
}

static void mu_iw_follow(void)
{
    const int most = mu_iw_all() - MU_IW_ROWS;
    if (mu_iw_top > mu_iw_sel) {
        mu_iw_top = mu_iw_sel;
    }
    if (mu_iw_top < mu_iw_sel - MU_IW_ROWS + 1) {
        mu_iw_top = mu_iw_sel - MU_IW_ROWS + 1;
    }
    if (mu_iw_top > most) {
        mu_iw_top = most > 0 ? most : 0;
    }
}

static void mu_iw_box(f32* b)
{
    const int n = mu_iw_all() < MU_IW_ROWS ? mu_iw_all() : MU_IW_ROWS;
    const f32 h = 34.0f + 25.0f * (f32) n + (mu_iw_leaves[0] != 0 ? 18.0f : 0.0f);
    f32 x = MU_IW_CX(mu_iw_door) - MU_IW_W * 0.5f;
    if (mu_iw_tag) {   /* the CPU TYPE window's */
        b[0] = MU_IW_CX(mu_iw_door) - 78.0f;
        b[1] = 317.0f;
        b[2] = b[0] + 156.0f;
        b[3] = 393.0f;
        return;
    }
    x = x < 34.0f ? 34.0f : x > 606.0f - MU_IW_W ? 606.0f - MU_IW_W : x;
    b[0] = x;
    b[1] = 352.0f - h * 0.5f;
    b[2] = x + MU_IW_W;
    b[3] = 352.0f + h * 0.5f;
}

static f32 mu_iw_alpha(void)
{
    return mu_mode_ease((f32) (mu_iw_t - 9) / 6.0f);
}

static void mu_iw_draw_window(void)
{
    const f32 u = mu_iw_t >= 9 ? 1.0f : (f32) mu_iw_t / 9.0f, a = mu_iw_alpha(), cx = MU_IW_CX(mu_iw_door);
    const f32 dim = 0.6f * u;
    f32 b[4], h, mid;
    int i, x, y;
    if (mu_iw_warm != 0) {   /* each kind of draw once, unseen, as the select starts (mu_ct_draw_window) */
        mu_iw_warm--;
        for (i = MU_ML_FLAT; i <= MU_ML_BOTH; i++) {
            if (mu_mode_use(MU_MP_PLATE)) {
                mu_mode_look(i, 0.0f, 0.0f, 0.0f, 0.0f);
                mu_mode_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
            }
        }
    }
    if (!mu_iw_open || mu_iw_t == 0) {
        return;
    }
    mu_ct_rect(-240.0f, -40.0f, 880.0f, 256.0f, 0.0f, 0.0f, 0.0f, dim);
    mu_ct_rect(-240.0f, 256.0f, cx - 73.0f, 452.0f, 0.0f, 0.0f, 0.0f, dim);
    mu_ct_rect(cx + 69.0f, 256.0f, 880.0f, 452.0f, 0.0f, 0.0f, 0.0f, dim);
    mu_ct_rect(-240.0f, 452.0f, 880.0f, 520.0f, 0.0f, 0.0f, 0.0f, dim);
    mu_iw_box(b);
    mid = (b[1] + b[3]) * 0.5f;
    h = (b[3] - b[1]) * 0.5f * u;
    if (h > 4.0f) {
        mu_ct_rect(b[0] + 3.0f, mid - h + 3.0f, b[2] - 3.0f, mid + h - 3.0f, 0.04f, 0.04f, 0.05f, u);
    }
    if (mu_mode_use(MU_MP_FRAME)) {   /* as mu_mode_draw's */
        const f32 e = 0.8f / MU_MODE_TPX, half = ((b[3] - b[1]) * 0.5f - 8.2f) * (u < 0.02f ? 0.02f : u);
        const f32 xs[4] = { b[0], b[0] + e, b[2] - e, b[2] };
        const f32 ys[4] = { mid - half - e, mid - half, mid + half, mid + half + e };
        static const f32 us[4] = { 0.0f, 0.5f, 1.5f, 2.0f }, vs[4] = { -1.0f, -0.5f, 0.5f, 1.0f };
        mu_mode_look(MU_ML_BOTH, 0.812f, 0.798f, 0.8f, 1.0f);
        for (y = 0; y < 3; y++) {
            for (x = 0; x < 3; x++) {
                mu_mode_quad(xs[x], ys[y], xs[x + 1], ys[y + 1], us[x], vs[y], us[x + 1], vs[y + 1]);
            }
        }
    }
    if (a <= 0.0f) {
        return;
    }
    mu_ct_rect(b[0] + 10.0f, b[1] + 21.0f, b[2] - 10.0f, b[1] + 22.2f, 0.6f, 0.6f, 0.64f, 0.8f * a);
    for (i = 0; mu_iw_tag && i < 2; i++) {
        mu_mode_row(b[0] + 6.0f, b[1] + 36.5f + 24.5f * (f32) i, 144.0f, 0.66f, i == mu_iw_sel, 0.0f, 0.0f, a);
    }
    if (mu_iw_tag) {
        return;
    }
    for (i = 0; i < MU_IW_ROWS && mu_iw_top + i < mu_iw_all(); i++) {
        const int at = mu_iw_top + i;
        const f32 ry = b[1] + 39.0f + 25.0f * (f32) i;
        mu_mode_row(b[0] + 6.0f, ry, MU_IW_W - 14.0f, 0.66f, at == mu_iw_sel, 0.0f, 0.0f, a);
        if (at < mu_iw_n) {
            mu_ct_icon_draw(mu_iw_row[at].character, b[0] + 18.0f, ry, mu_iw_row[at].state != 0 ? 0.5f * a : a);
        }
    }
    if (mu_iw_all() > MU_IW_ROWS) {
        const f32 all = 25.0f * (f32) MU_IW_ROWS - 3.0f, t = b[1] + 28.0f, n = (f32) mu_iw_all();
        const f32 len = all * (f32) MU_IW_ROWS / n > 8.0f ? all * (f32) MU_IW_ROWS / n : 8.0f;
        const f32 o = (all - len) * (f32) mu_iw_top / (n - (f32) MU_IW_ROWS);
        mu_ct_rect(b[2] - 7.0f, t, b[2] - 5.0f, t + all, 0.25f, 0.25f, 0.28f, a);
        mu_ct_rect(b[2] - 7.0f, t + o, b[2] - 5.0f, t + o + len, 0.78f, 0.78f, 0.82f, a);
    }
}

static void mu_iw_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) gobj;
    if (pass != 2 || (mu_iw_warm == 0 && (!mu_iw_open || mu_iw_t == 0))) {
        return;
    }
    mu_mode_gx();
    mu_mode_px_x = MU_CT_PX_X;
    mu_iw_draw_window();
    mu_mode_px_x = MU_MODE_PX;
    HSD_StateInvalidate(-1);
}

/* The asked players' stock icons, in their ports; the ports being chosen. */
static void mu_iw_draw_icons(HSD_GObj* gobj, intptr_t pass)
{
    int i, any = 0;
    (void) gobj;
    for (i = 0; i < 4; i++) {
        any |= mu_ps_asked(i) || mu_cp[i].u != 0 || (mu_rp_on && mu_ps_sign[i].word == MU_PS_ICON);
    }
    if (pass != 2 || !any) {
        return;
    }
    mu_mode_gx();
    mu_mode_px_x = MU_CT_PX_X;
    for (i = 0; i < 4; i++) {
        const int kind = mu_lobby.port[i].asked_character;
        if (mu_rp_on) {
            mu_rp_icon(i);
        } else if (mu_ps_asked(i) && kind >= 0 && kind < CKind_Playable_Count) {
            mu_ct_icon_at(kind, MU_IW_CX(i) - 18.0f, 288.0f, 36.0f, (f32) mu_iw_wait[i] / 10.0f);
        }
    }
    mu_cp_draw();
    mu_mode_px_x = MU_MODE_PX;
    HSD_StateInvalidate(-1);
}

static void mu_iw_put(int kind, f32 x, f32 y, const char* s, const GXColor* c)
{
    if (mu_iw_text[kind] != NULL && s[0] != 0) {
        mu_ct_put(mu_iw_text[kind], x, y, s, c);
    }
}

static void mu_iw_write(void)
{
    f32 b[4];
    char s[64];
    int i;
    for (i = MU_IX_TITLE; i <= MU_IX_ROW; i++) {
        if (mu_iw_text[i] == NULL) {
            return;
        }
        HSD_SisLib_803A7664(mu_iw_text[i]);
    }
    mu_iw_box(b);
    snprintf(s, sizeof s, "PORT %d", mu_iw_door + 1);
    mu_iw_put(MU_IX_TITLE, b[0] + 12.0f, b[1] + 12.0f, s, &mu_ct_head);
    if (mu_iw_tag) {
        for (i = 0; i < 2; i++) {
            mu_iw_put(MU_IX_ROW, b[0] + 21.0f, b[1] + 36.5f + 24.5f * (f32) i, i == 0 ? "Tag" : "Profile",
                      i == mu_iw_sel ? &mu_ct_white : &mu_ct_soft);
        }
        return;
    }
    mu_iw_put(MU_IX_SIDE, b[2] - 12.0f, b[1] + 12.0f, "Your lobby", &mu_ct_head);
    for (i = 0; i < MU_IW_ROWS && mu_iw_top + i < mu_iw_all(); i++) {
        const int at = mu_iw_top + i, on = at == mu_iw_sel;
        const f32 y = b[1] + 39.0f + 25.0f * (f32) i;
        const MuEventRoomInfo* r = &mu_iw_row[at];
        if (at >= mu_iw_n) {
            mu_iw_put(MU_IX_NAME, b[0] + 20.0f, y, "CPU", on ? &mu_ct_white : &mu_ct_soft);
            continue;
        }
        mu_iw_put(MU_IX_NAME, b[0] + (r->character >= 0 ? 43.0f : 20.0f), y, r->name,
                  r->state != 0 ? &mu_ct_grey : on ? &mu_ct_white : &mu_ct_soft);
        mu_iw_put(MU_IX_PLACE, b[2] - 34.0f, y, r->place, r->state == 1 ? &mu_ct_gold : &mu_ct_soft);
    }
    if (mu_iw_leaves[0] != 0) {
        snprintf(s, sizeof s, "Inviting takes you out of %s", mu_iw_leaves);
        mu_iw_put(MU_IX_FOOT, (b[0] + b[2]) * 0.5f, b[3] - 13.0f, s, &mu_ct_gold);
    }
}

/* The words in a chooser's box. */
static void mu_cp_write(int k)
{
    int at;
    const int n = mu_cp_share(k, &at);
    const f32 x = mu_cp[k].x;
    GXColor c = { 0, 0, 0, 255 };
    if (n == 0) {
        return;
    }
    if (at == 0) {
        mu_iw_put(MU_IX_WAIT, x, 283.0f, "Choose your", &mu_ct_white);
        mu_iw_put(MU_IX_WAIT, x, 299.0f, "port", &mu_ct_white);
        mu_iw_put(MU_IX_TAKE, x, 422.0f, "A - Take   B - Back", &mu_ct_gold);
    }
    c.r = (u8) (255.0f * mu_cp_edge[mu_cp[k].port][0]);
    c.g = (u8) (255.0f * mu_cp_edge[mu_cp[k].port][1]);
    c.b = (u8) (255.0f * mu_cp_edge[mu_cp[k].port][2]);
    mu_iw_put(n > 2 ? MU_IX_MANY : n > 1 ? MU_IX_TWO : MU_IX_ONE, x,
              n > 1 ? 398.0f + ((f32) at - 0.5f * (f32) (n - 1)) * (n > 2 ? 10.5f : 14.0f) : 399.0f, mu_lobby.choose_name[k], &c);
}

/* The ports somebody was asked to. */
static void mu_iw_ports(void)
{
    static const char* const dots[3] = { "Invited.", "Invited..", "Invited..." };
    char says[sizeof mu_iw_says];
    int i, h, n = 0;
    memset(says, 0, sizeof says);
    for (i = 0; i < 4; i++) {
        const MuLobbyPortInfo* p = &mu_lobby.port[i];
        const int asked = mu_ps_asked(i);
        const int no = mu_ps_room() && mu_ps_free(i) && i < mu_lobby.ports && p->asked == 2 && !mu_rp_on;
        int over = 0;
        for (h = 0; h < 4; h++) {
            over |= mu_iw_over[h] == i + 1;
        }
        mu_iw_wait[i] = (u8) (!asked ? 0 : mu_iw_wait[i] < 10 ? mu_iw_wait[i] + 1 : 10);
        n += snprintf(says + n, sizeof says - (size_t) n, "%d%d%d%s|", mu_ps_slot(i),
                      asked ? 1 + (int) (mu_iw_clock / 20 % 3) : no ? 4 : 0, asked && over && !mu_iw_open,
                      asked || no ? p->asked_name : "");
        if (mu_rp_on) {
            n += mu_rp_said(i, says + n, (int) sizeof says - n);
        }
        if (mu_cp_home(i)) {
            n += snprintf(says + n, sizeof says - (size_t) n, "%d,%d,%s|", mu_cp[i].port, (int) (4.0f * mu_cp[i].x + 0.5f),
                          mu_lobby.choose_name[i]);
        }
    }
    if (mu_iw_said && strcmp(says, mu_iw_says) == 0) {
        return;
    }
    memcpy(mu_iw_says, says, sizeof says);
    mu_iw_said = 1;
    for (i = MU_IX_WHO; i < MU_IX_N; i++) {
        HSD_SisLib_803A7664(mu_iw_text[i]);
        mu_iw_text[i]->hidden = 0;
    }
    for (i = 0; i < 4; i++) {
        const MuLobbyPortInfo* p = &mu_lobby.port[i];
        const f32 x = MU_IW_CX(i);
        mu_cp_write(i);
        if (mu_rp_on) {
            mu_rp_write(i, x, dots[mu_iw_clock / 20 % 3]);
        } else if (mu_ps_asked(i)) {
            mu_iw_put(MU_IX_WHO, x, 340.0f, p->asked_name, &mu_ct_white);
            mu_iw_put(MU_IX_WAIT, x, 362.0f, dots[mu_iw_clock / 20 % 3], &mu_ct_gold);
            for (h = 0; h < 4 && !mu_iw_open; h++) {
                if (mu_iw_over[h] == i + 1) {
                    mu_iw_put(MU_IX_KEY, x, 421.0f, "A - Cancel", &mu_ct_gold);
                    break;
                }
            }
        } else if (mu_ps_room() && mu_ps_free(i) && i < mu_lobby.ports && p->asked == 2) {
            char s[40];
            snprintf(s, sizeof s, "%s said no", p->asked_name);
            mu_iw_put(MU_IX_NO, x, 421.0f, s, &mu_ct_red);
        }
    }
}

static void mu_iw_begin(const struct CSSCursorData* c)
{
    sfxForward();
    mu_iw_open = 1;
    mu_iw_closing = 0;
    mu_iw_t = 0;
    mu_iw_pad = (u8) (c->x4 & 3);
    mu_iw_hold = 0;
    mu_iw_last = 0;
    mu_iw_dirty = 1;
}

/* A on a player's own name tag in a room's select: Tag or Profile (the user, 2026-12-23). */
static void mu_iw_tag_press(struct CSSCursorData* c)
{
    if (mu_iw_open || !mu_iw_loaded || mu_iw_carrier == NULL) {
        lbAudioAx_80024030(3);
        return;
    }
    mu_iw_tag = 1;
    mu_iw_door = c->x4;
    mu_iw_sel = mu_iw_top = 0;
    mu_iw_begin(c);
}

static void mu_iw_tag_choose(void)
{
    struct CSSCursorData* c = mnCharSel_804A0BC0[mu_iw_pad];
    HSD_JObj* j = NULL;
    Point3d v;
    mu_iw_closing = 1;
    if (mu_iw_sel == 1) {
        if (mu_lobby_profile_open(mu_iw_door)) {
            sfxForward();
        } else {
            lbAudioAx_80024030(3);
        }
        return;
    }
    /* vanilla's own list, as its press on the tag opens it */
    lb_80011E24(mnCharSel_804D6CC0, &j, mnCharSel_803F0E8C[mu_iw_door].list_joint, -1);
    lb_8000B1CC(j, NULL, &v);
    c->xC = v.x;
    c->x10 = v.y - 5.0f;
    mnCharSel_803F0E8C[mu_iw_door].data->state = 1;
}

static void mu_iw_press(struct CSSCursorData* c, int door)
{
    if (mu_iw_open) {
        lbAudioAx_80024030(3);
        return;
    }
    mu_iw_tag = 0;
    mu_iw_door = (u8) door;
    mu_iw_sel = mu_iw_top = 0;
    mu_iw_n = 0;
    mu_iw_list();
    mu_iw_sel = 0;
    if (mu_iw_sent[door] != 0 || mu_iw_all() == 0) {
        lbAudioAx_80024030(3);
        return;
    }
    if (mu_iw_n == 0) {   /* nobody to ask */
        mu_ps_add_cpu(door, c);
        return;
    }
    mu_iw_begin(c);
}

static void mu_iw_choose(void)
{
    MuEventRoomInfo q;
    int i;
    if (mu_iw_tag) {
        mu_iw_tag_choose();
        return;
    }
    if (mu_iw_sel >= mu_iw_n) {
        mu_iw_closing = 1;
        mu_ps_add_cpu(mu_iw_door, mnCharSel_804A0BC0[mu_iw_pad]);
        return;
    }
    if (mu_iw_row[mu_iw_sel].state != 0) {
        lbAudioAx_80024030(3);
        return;
    }
    mu_iw_fill(&q);
    q.row = mu_iw_sel;
    q.port = mu_iw_door;
    if (mu_ps_max == 2) {   /* a room of two has ports 1 and 2 */
        q.opener = q.opener > 1 ? 1 : q.opener;
        q.port = !q.opener;
    }
    for (i = 0; i < 4; i++) {
        const PlayerInitData* p = &mnCharSel_804D6CB0->vs.start.players[i];
        q.cpu_character[i] = -1;
        if (mu_ps_max == 2 || mu_rp_on) {   /* (a VS room has its ports already) */
            continue;
        }
        if (mu_ps_free(i) && i != mu_iw_door) {
            q.ports |= 1u << i;
        }
        if (mnCharSel_803F0DFC.doors[i].p_kind == 1) {
            const MuLobbyDoor d = mu_lobby_door_now(i);
            q.cpu_level[i] = (s8) (p->cpu_level > 0 ? p->cpu_level : 9);
            q.cpu_character[i] = d.character;
            q.cpu_costume[i] = d.costume;
        }
    }
    if (!mu_event_room(MU_ER_ASK, &q)) {
        lbAudioAx_80024030(3);
        mu_iw_list();
        return;
    }
    mu_iw_sent[mu_iw_door] = 60;
    sfxForward();
    mu_iw_closing = 1;
}

static void mu_iw_input(void)
{
    const u32 trigger = HSD_PadCopyStatus[mu_iw_pad].trigger;
    const int ud = -mu_mode_dir(mu_iw_pad, HSD_PAD_DPADDOWN, HSD_PAD_DPADUP, 1);
    int fire;
    if (ud == 0 || ud != mu_iw_last) {
        mu_iw_hold = 0;
    }
    mu_iw_last = (s8) ud;
    fire = ud != 0 && (mu_iw_hold == 0 || (mu_iw_hold >= 14 && (mu_iw_hold - 14) % 4 == 0));
    if (ud != 0) {
        mu_iw_hold = (u8) (mu_iw_hold < 200 ? mu_iw_hold + 1 : 197);
    }
    if (mu_iw_t < 12) {
        return;
    }
    if (trigger & (HSD_PAD_A | HSD_PAD_START)) {
        mu_iw_choose();
    } else if (trigger & HSD_PAD_B) {
        sfxBack();
        mu_iw_closing = 1;
    } else if (fire) {
        mu_iw_sel = (mu_iw_sel + mu_iw_all() + ud) % mu_iw_all();
        mu_iw_follow();
        mu_iw_dirty = 1;
        sfxMove();
    }
}

/* The select's texts went (Name Entry over it): these with them. */
static void mu_iw_drop(void)
{
    int i;
    mu_iw_carrier = mu_iw_icons = NULL;
    for (i = 0; i < MU_IX_N; i++) {
        mu_iw_text[i] = NULL;
    }
    mu_iw_open = 0;
    mu_iw_t = 0;
    mu_iw_said = 0;
}

static void mu_iw_make(void)
{
    int i;
    if (mu_rp_on && mu_ct_icon[CKind_Mario].img == NULL) {
        mu_ct_icons_load();   /* (the CPU TYPE window has them, where this select has one) */
    }
    mu_iw_icons = HSD_SisLib_803A6754(0, mu_lobby_text_ctx);
    mu_iw_icons->hidden = 1;
    if (mu_iw_icons->entity != NULL) {
        mu_iw_icons->entity->render_cb = mu_iw_draw_icons;
    }
    for (i = MU_IX_N - 1; i >= 0; i--) {
        if (i == MU_IX_ROW) {
            mu_iw_carrier = HSD_SisLib_803A6754(0, mu_lobby_text_ctx);
            mu_iw_carrier->hidden = 1;
            if (mu_iw_carrier->entity != NULL) {
                mu_iw_carrier->entity->render_cb = mu_iw_draw;
            }
            mu_mode_over(mu_iw_carrier, 0x90);
        }
        mu_iw_text[i] = mu_ct_text_new(mu_iw_kinds[i].sx, mu_iw_kinds[i].sy, mu_iw_kinds[i].w, mu_iw_kinds[i].align);
        if (i <= MU_IX_ROW) {
            mu_mode_over(mu_iw_text[i], 0x91);
        }
    }
    mu_iw_said = 0;
    mu_iw_warm = 8;
}

/* What the window needs from the disc: as the select loads, when a lobby is open. */
static void mu_iw_load(void)
{
    MuEventRoomInfo q;
    mu_iw_fill(&q);
    mu_iw_loaded = (u8) (mu_event_room(MU_ER_OPEN, &q) != 0);
    if (mu_iw_loaded) {
        mu_mode_load_parts();
        mu_ct_icons_load();
    }
}

/* Each frame of the select (mnCharSel_Scene_OnFrame). */
static void mu_iw_frame(void)
{
    int i;
    if ((!mu_ps_on && !mu_rp_on) || mnCharSel_804D6CF6 == 5) {
        return;
    }
    if (!mu_iw_loaded || !mu_lobby_text_ctx_set) {
        return;
    }
    if (mu_iw_clock++ % 20 == 0) {
        MuEventRoomInfo q;
        mu_iw_fill(&q);
        mu_ps_net = (u8) (mu_event_room(MU_ER_OPEN, &q) != 0 && q.row > 0);
    }
    if (mu_iw_carrier == NULL) {
        mu_iw_make();
    }
    mu_ps_room_look();
    mu_cp_frame();
    for (i = 0; i < 4; i++) {
        if (mu_iw_sent[i] != 0 && (mu_ps_asked(i) || --mu_iw_sent[i] == 0)) {
            mu_iw_sent[i] = 0;
        }
    }
    mu_iw_ports();
    if (!mu_iw_open) {
        return;
    }
    if (mnCharSel_804D6CF6 != 0 ||
        (mu_iw_tag ? mnCharSel_803F0DFC.doors[mu_iw_door].p_kind != 0 || HSD_PadCopyStatus[mu_iw_pad].err != 0
                   : !mu_ps_free(mu_iw_door) || !mu_ps_net))
    {
        mu_iw_closing = 1;   /* somebody has the port now */
    }
    mu_mode_clock++;
    if (mu_iw_closing) {
        if (mu_iw_t != 0) {
            mu_iw_t--;
        }
    } else {
        if (mu_iw_t < 15) {
            mu_iw_t++;
        }
        if (mu_iw_clock % 15 == 0 && !mu_iw_tag) {
            mu_iw_list();
            mu_iw_follow();
        }
        if (mu_iw_all() == 0) {
            mu_iw_closing = 1;
        } else {
            mu_iw_input();
        }
    }
    if (mu_iw_t == 0) {
        mu_iw_open = 0;
    } else if (mu_iw_dirty) {
        mu_iw_dirty = 0;
        mu_iw_write();
    }
    for (i = MU_IX_TITLE; i <= MU_IX_ROW; i++) {
        const u8 v = (u8) (255.0f * mu_iw_alpha() + 0.5f);
        mu_iw_text[i]->text_color.a = v;
        mu_iw_text[i]->active_color.a = v;
        mu_iw_text[i]->hidden = v == 0;
    }
}
