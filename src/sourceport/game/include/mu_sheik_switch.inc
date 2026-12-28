/* SPDX-License-Identifier: GPL-2.0-or-later
 * Zelda or Sheik on a lobby room's select (docs/sheik-switch-2026-12-26.md): two icons right below a port's HMN button once
 * its coin is on Zelda. Included by mn/mncharsel.c, after the CPU TYPE window and the room's ports, whose drawing and
 * whose rules for a CPU's port it uses. What the port has is players[].ckind, as for any fighter, so the room sends it
 * as a pick like another; mu_css_ckind (mncharsel.c) reads it. Slippi's own selects keep Slippi's (shim/mu_slippi_chat.c).
 */

#define MU_ZS_TOP 284.2f        /* the icons' top edge, right below the button (its lower edge is at 278.3) */
#define MU_ZS_X(i, n) (MU_CT_CX(i) - 44.0f + 28.0f * (f32) (n))
#define MU_ZS_HW 12.4f          /* half an icon's box, and its thin silver edge */
#define MU_ZS_HH 10.8f
#define MU_ZS_EDGE 1.2f
#define MU_ZS_TIP_X 47.0f       /* the hand is drawn this far from its place to its fingertip: the button's own bounds */
#define MU_ZS_TIP_Y 8.0f        /* (togglebtn_left, _right) allow for the same */
#define MU_ZS_FACE 10.2f        /* half the fighter's picture */
#define MU_ZS_OPEN 10           /* the tag list's unrolling: joint 0x70's height, frames 0-10, and 20-30 back */
#define MU_ZS_FLASH 10          /* a fighter tile's own flash as it is picked: joint 0x1C's colour, frames 10-22 */
#define MU_ZS_FLASH_END 22
#define MU_ZS_ASK 16            /* frames between looks for a picture that wasn't ready, or a skin that changed */

typedef struct MuZsPort {
    u8 there, open;             /* the switch belongs on the port; its frames out, 0-10 */
    u8 flash[2];                /* a frame of the flash; past its end: none */
    s8 form;                    /* the one in use as last shown, -1 none yet */
    u8 ask;
    int costume;
    f32 lit[2];
    struct HSD_ImageDesc* own[2];   /* the icon of a skin worn in it, else NULL */
    char name[24];              /* whose port it was: another player starts with Zelda */
} MuZsPort;
static MuZsPort mu_zs[4];

static int mu_zs_has(int i)
{
    const CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
    const struct CSSCharModel* coin = mnCharSel_804A0BD0[i];
    const int kind = i < mu_lobby.ports ? mu_lobby.port[i].kind : 0;
    int c;
    if (!mu_lobby_on || !mu_lobby_have || !mu_rp_on || mu_ir_on || mu_ip_on || (kind != 1 && kind != 2) || (d->p_kind != 0 && d->p_kind != 1) ||
        d->sel_icon >= CSS_NONE || icons[d->sel_icon].char_kind != CKind_Zelda || coin == NULL || coin->x5 != 0 || mu_rp_moves(i) ||
        mu_ct_his(i) || mnCharSel_803F0E8C[i].data == NULL || mnCharSel_803F0E8C[i].data->state != 0)
    {
        return 0;
    }
    for (c = 0; c < 4; c++) {   /* the coin in a hand */
        if (mnCharSel_804A0BC0[c] != NULL && mnCharSel_804A0BC0[c]->x5 == 1 && mnCharSel_804A0BC0[c]->x6 == i) {
            return 0;
        }
    }
    return 1;
}

/* May this hand change port i's: its own player's, or a CPU's by whom the room lets change it. */
static int mu_zs_may(const struct CSSCursorData* c, int i)
{
    if (mu_lobby.phase != 0 || mu_lobby_set_waiting()) {
        return 0;
    }
    if (mu_lobby.port[i].kind == 2) {
        return (mu_ct_s.room[i] & 1) != 0 ? (mu_ct_s.room[i] & 2) != 0 : mu_rp_owner();   /* an AI's rule, once it is known */
    }
    return i == c->x4 && mu_lobby_ours(i);
}

/* Which of port i's two the hand is on: 0 Zelda, 1 Sheik, -1 neither. */
static int mu_zs_over(const struct CSSCursorData* c, int i)
{
    const f32 x = 320.0f + c->xC / MU_CT_PX_X + MU_ZS_TIP_X, y = 240.0f - c->x10 / MU_MODE_PX + MU_ZS_TIP_Y;   /* the fingertip */
    int n;
    if (c->x5 == 1 || c->x5 == 3 || y < MU_ZS_TOP - MU_ZS_EDGE || y > MU_ZS_TOP + 2.0f * MU_ZS_HH + MU_ZS_EDGE) {
        return -1;
    }
    for (n = 0; n < 2; n++) {
        const f32 d = x - MU_ZS_X(i, n);
        if (d >= -14.0f && d < 14.0f) {
            return n;
        }
    }
    return -1;
}

/* A pressed: 1 when it was on a switch. */
static int mu_zs_try(const struct CSSCursorData* c)
{
    int i;
    if (mnCharSel_804D6CF6 != 0) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        const int n = mu_zs[i].there && mu_zs[i].open != 0 ? mu_zs_over(c, i) : -1;
        if (n < 0) {
            continue;
        }
        if (!mu_zs_may(c, i) || n == (mu_css_ckind(i) == CKind_Seak)) {
            lbAudioAx_80024030(3);
            return 1;
        }
        mnCharSel_804D6CB0->vs.start.players[i].ckind = n ? CKind_Seak : CKind_Zelda;
        mu_zs_form[i] = (u8) n;
        lbAudioAx_800237A8(0xB8, 0x7F, 0x40);   /* as a coin put down, and who it is now */
        gm_80168C5C(n ? CKind_Seak : CKind_Zelda);
        mnCharSel_8025DB34((u8) i);
        return 1;
    }
    return 0;
}

/* The room puts its port on door i (mu_lobby_apply_door, before the door is drawn). */
static void mu_zs_room(int i, int character)
{
    MuZsPort* p = &mu_zs[i];
    const char* name = i < mu_lobby.ports ? mu_lobby.port[i].name : "";
    if (character == CKind_Zelda || character == CKind_Seak) {
        mu_zs_form[i] = character == CKind_Seak;
    } else if (i >= mu_lobby.ports || mu_lobby.port[i].kind == 0 || strncmp(p->name, name, sizeof p->name - 1) != 0) {
        mu_zs_form[i] = 0;
    }
    strncpy(p->name, name, sizeof p->name - 1);
}

static void mu_zs_enter(void)
{
    int i;
    memset(mu_zs, 0, sizeof mu_zs);
    for (i = 0; i < 4; i++) {
        mu_zs[i].form = -1;
        mu_zs[i].flash[0] = mu_zs[i].flash[1] = 255;
        mu_zs_form[i] = 0;   /* (what a port has comes from the room) */
        if (i < mu_lobby.ports) {
            mu_zs_room(i, mu_lobby.port[i].character);
        }
    }
}

static void mu_zs_frame(void)
{
    int i, n, h;
    for (i = 0; i < 4; i++) {
        MuZsPort* p = &mu_zs[i];
        const int form = mu_css_ckind(i) == CKind_Seak;
        int over = -1;
        p->there = (u8) mu_zs_has(i);
        if (p->there) {
            const int costume = mnCharSel_804D6CB0->vs.start.players[i].color;
            mu_zs_form[i] = (u8) form;
            if (p->open < MU_ZS_OPEN) {
                p->open++;
            }
            if (p->form != form) {
                if (p->form >= 0 && p->open == MU_ZS_OPEN) {
                    p->flash[form] = MU_ZS_FLASH;
                }
                p->form = (s8) form;
            }
            if (costume != p->costume || p->ask == 0) {
                p->costume = costume;
                p->ask = MU_ZS_ASK;
                p->own[0] = mu_cosmetics_door_icon(i, CKind_Zelda, costume);
                p->own[1] = mu_cosmetics_door_icon(i, CKind_Seak, costume);
                if (form) {
                    mu_css_skin_pictures(i, CKind_Seak, costume);   /* her portrait is made apart from the game: there by now? */
                }
            }
            p->ask--;
        } else {
            if (p->open != 0) {
                p->open--;
            } else {
                p->form = -1;
            }
        }
        for (h = 0; h < 4 && p->there; h++) {
            const struct CSSCursorData* c = mnCharSel_804A0BC0[h];
            if (c != NULL && HSD_PadCopyStatus[h].err == 0 && mu_zs_may(c, i) && mu_zs_over(c, i) >= 0) {
                over = mu_zs_over(c, i);
            }
        }
        for (n = 0; n < 2; n++) {
            const f32 to = (p->form == 1) == n ? 1.0f : over == n ? 0.75f : 0.4f;   /* Slippi's switch's own brightness */
            const f32 d = to - p->lit[n];
            p->lit[n] += d > 0.1f ? 0.1f : d < -0.1f ? -0.1f : d;
            if (p->flash[n] < 255) {
                p->flash[n]++;
            }
        }
    }
}

/* With the select's other pictures over its doors (mu_stamp_draw). 1 when something was drawn. */
static int mu_zs_draw(void)
{
    int i, n, any = 0;
    for (i = 0; i < 4; i++) {
        const MuZsPort* p = &mu_zs[i];
        const f32 u = (f32) p->open / (f32) MU_ZS_OPEN, open = 0.003174f + (1.0f - 0.003174f) * u * u * (3.0f - 2.0f * u);
        const f32 y0 = MU_ZS_TOP, y1 = MU_ZS_TOP + 2.0f * MU_ZS_HH * open;
        if (p->open == 0) {
            continue;
        }
        if (!any) {
            any = 1;
            mu_mode_gx();
            mu_mode_px_x = MU_CT_PX_X;
        }
        for (n = 0; n < 2; n++) {
            const f32 x = MU_ZS_X(i, n), l = p->lit[n];
            const int base = mu_cosmetics_base(0, i, n ? CKind_Seak : CKind_Zelda, p->costume);
            const MuSfxWord* w = &mu_zs_icon[n][base > 0 && base < MU_ZS_COSTUMES ? base : 0];
            MuSfxWord own;
            if (!mu_mode_use(MU_MP_PLATE)) {   /* (a flat box still names a picture) */
                continue;
            }
            mu_ct_rect(x - MU_ZS_HW - MU_ZS_EDGE, y0 - MU_ZS_EDGE, x + MU_ZS_HW + MU_ZS_EDGE, y1 + MU_ZS_EDGE, l * 0.74f, l * 0.74f, l * 0.8f, 1.0f);
            mu_ct_rect(x - MU_ZS_HW, y0, x + MU_ZS_HW, y1, l * 0.05f, l * 0.12f, l * 0.24f, 1.0f);
            if (p->own[n] != NULL) {
                memset(&own, 0, sizeof own);
                own.img = DP(p->own[n]->image_ptr);
                own.w = p->own[n]->width;
                own.h = p->own[n]->height;
                own.fmt = (u8) p->own[n]->format;
                w = &own;
            }
            mu_ct_word_in(w, x - MU_ZS_FACE, y0 + 0.6f * open, 2.0f * MU_ZS_FACE, y1 - y0 - 1.2f * open, l, 1.0f);
            if (p->flash[n] < MU_ZS_FLASH_END) {   /* the tile's: 0 at 10, .6 at 13, 0 at 16, .6 at 19, 0 at 22 */
                const int k = (p->flash[n] - MU_ZS_FLASH) % 6;
                mu_ct_rect(x - MU_ZS_HW, y0, x + MU_ZS_HW, y1, 1.0f, 1.0f, 1.0f, 0.2f * (f32) (k < 3 ? k : 6 - k));
            }
        }
    }
    if (any) {
        mu_mode_px_x = MU_MODE_PX;
    }
    return any;
}
