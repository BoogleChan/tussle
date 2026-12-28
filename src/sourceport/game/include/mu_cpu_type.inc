/* The CPU TYPE window on the character select (docs/phillip-on-the-select-2026-12-21.md; the user's mockup,
 * tools/melee_mockup/examples/cpu-picker). Part of mn/mncharsel.c, which includes it after the Game mode window, whose
 * parts and drawing (mu_mode_*) it uses.
 * A on a CPU's name tag, on VS mode's Melee select: who plays it, Melee's CPU or Phillip; Phillip's AI and the player he
 * plays like; the presets (Auto, the levels, Basic, the pros), whose AI follows the match and downloads by itself; the
 * AIs downloaded; the server's. Places are the 640x480 picture's pixels, y down.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_phillip_menu.h"

/* The host's C library's (mu_shim.h). */
int snprintf(char* s, __SIZE_TYPE__ n, const char* format, ...) __attribute__((format(printf, 3, 4)));
char* strstr(const char* s, const char* find);
char* strncat(char* to, const char* from, __SIZE_TYPE__ n);

#define MU_CT_W 156.0f          /* the window on the port */
#define MU_CT_MID 355.0f
#define MU_CT_MORE 212.0f       /* what it opens beside a list */
#define MU_CT_ROWS 6            /* a list's rows, its last one apart */
#define MU_CT_LIST 512
/* A pixel across: the select's camera is 1.21667 wide to its 1 high, and the picture 4 to 3. */
#define MU_CT_PX_X (MU_MODE_PX * 1.216667f * 0.75f)
static f32 mu_ps_door_px(int i);   /* (a Training CE event's doors stand elsewhere) */
#define MU_CT_CX(i) (mu_ps_on ? mu_ps_door_px(i) : 109.0f + 140.4f * (f32) (i))
enum { MU_CT_TYPE, MU_CT_PHILLIP, MU_CT_PRESETS, MU_CT_MINE, MU_CT_SHOP };
/* Numbers in the lists after the host's (1 Auto, 2 and up an AI, the other presets). */
enum { MU_CT_BEST = 1, MU_CT_GET_MORE = -2, MU_CT_AGAIN = -3, MU_CT_ONE = -4 };

/* The texts, by letter size, place in the line and width. */
enum { MU_CX_TITLE, MU_CX_COUNT, MU_CX_ROW, MU_CX_LABEL, MU_CX_VALUE, MU_CX_FOOT, MU_CX_HEAD, MU_CX_SAY, MU_CX_KEY,
       MU_CX_FACT, MU_CX_PCT, MU_CX_N };
static const struct { f32 sx, sy, w; u8 align; } mu_ct_kinds[MU_CX_N] = {
    { 0.42f, 0.46f, 200.0f, 0 }, { 0.42f, 0.46f, 120.0f, 2 }, { 0.48f, 0.52f, 100.0f, 0 }, { 0.38f, 0.42f, 130.0f, 0 },
    { 0.44f, 0.50f, 80.0f, 1 },  { 0.38f, 0.42f, 140.0f, 1 }, { 0.52f, 0.56f, 190.0f, 0 }, { 0.42f, 0.46f, 196.0f, 0 },
    { 0.40f, 0.44f, 82.0f, 0 },  { 0.40f, 0.44f, 108.0f, 0 }, { 0.36f, 0.42f, 32.0f, 2 },
};
static const GXColor mu_ct_white = { 255, 255, 255, 255 }, mu_ct_soft = { 199, 199, 209, 255 };
static const GXColor mu_ct_gold = { 255, 203, 75, 255 }, mu_ct_red = { 255, 115, 97, 255 };
static const GXColor mu_ct_grey = { 168, 168, 179, 255 }, mu_ct_head = { 204, 204, 214, 255 };
static const GXColor mu_ct_green = { 70, 220, 70, 255 };

typedef struct MuCtView { u8 page; s16 sel, top; } MuCtView;

static u8 mu_ct_on;             /* this select has the window */
static u8 mu_ct_open;           /* and it is open: the hands wait */
static u8 mu_ct_closing, mu_ct_t, mu_ct_pad, mu_ct_port;
static s8 mu_ct_k;              /* a page's turn: -5 to -1 the old one goes, 0-8 the window's size, 9-14 the new one comes */
static u8 mu_ct_turned;         /* it has turned: a page opened straight away has nothing to ease in */
static MuCtView mu_ct_now, mu_ct_view;   /* where the player is; what is drawn */
static f32 mu_ct_from[4], mu_ct_to[4];
static int mu_ct_ai;            /* Phillip's page until OK: his AI and the player */
static char mu_ct_like[24];
static int mu_ct_stepped;       /* the one AI picked, still among the presets */
static char mu_ct_likes[MU_CT_LIST][24];
static int mu_ct_likes_n;
static s32 mu_ct_mine[MU_CT_LIST + 2], mu_ct_shop[MU_CT_LIST + 2];   /* the lists, their last row included */
static s32 mu_ct_pre[33];       /* the presets, then Pick one AI */
static int mu_ct_mine_n, mu_ct_shop_n, mu_ct_pre_n;
static u8 mu_ct_refreshing;
static u8 mu_ct_dirty, mu_ct_hold, mu_ct_lit, mu_ct_hit[2], mu_ct_warm;
static s8 mu_ct_last;
static MuCtState mu_ct_s;
static HSD_Text* mu_ct_carrier;          /* its draw is the window's; there as long as the select's texts */
static HSD_Text* mu_ct_text[MU_CX_N];    /* while it is open */
static MuSfxWord mu_ct_icon[CKind_Playable_Count];   /* the fighters' stock icons */
#define MU_ZS_COSTUMES 5
static MuSfxWord mu_zs_icon[2][MU_ZS_COSTUMES];      /* Zelda's and Sheik's in each costume, on a room's select (mu_sheik_switch.inc) */

/* The door's panel: CPU Level's, saying Phillip and his AI for a CPU he plays. */
static u8 mu_ct_shown[4];       /* the panel says Phillip */
static u8 mu_ct_shut[4];        /* frames left of closing it for another answer */
static u8 mu_ct_up[4];          /* the AI's name: 0 away, 10 in place */
static u8 mu_ct_was_cpu[4], mu_ct_was_kind[4];
static u8 mu_ct_known;          /* the host has read its AIs, and the ports have been given their fighters */
static HSD_JObj* mu_ct_panel[4];
static HSD_TObj* mu_ct_word[4];
static struct HSD_ImageDesc* mu_ct_word_was[4];
static HSD_DObj* mu_ct_bar[4][4];
static HSD_JObj* mu_ct_knob[4];
static HSD_Text* mu_ct_name[4];
static char mu_ct_name_is[4][48];
static u8 mu_ct_name_look[4];
/* A preset gets the AI it wants by itself, once the fighters have stayed the same for a second. */
static u8 mu_ct_rest[4];
static u32 mu_ct_rest_key[4];
static int mu_ct_asked[4];      /* the AI asked for: once, until the player chooses again */
static u8 mu_ct_list_asked;     /* the server's list, when there is none */
static u8 mu_ct_px[88 * 16 / 2] __attribute__((aligned(32)));
static struct HSD_ImageDesc mu_ct_desc __attribute__((aligned(32)));
static u8 mu_ct_made;

static int mu_ct_his(int i)   /* port i's CPU is Phillip's */
{
    return mu_ct_on && mu_ct_s.ai[i] != 0;
}

static int mu_ct_kind(int i)   /* its fighter; -1 none yet */
{
    const int c = mnCharSel_804D6CB0->vs.start.players[i].ckind;
    return mnCharSel_803F0DFC.doors[i].sel_icon < CSS_NONE && c >= 0 && c < CKind_Playable_Count ? c : -1;
}

static int mu_ct_foe(int i)   /* the first other fighter, whom he plays against (phillip_ai.cpp prepare_match) */
{
    int k;
    for (k = 0; k < 4; k++) {
        if (k != i && !CSS_CLOSED(mnCharSel_803F0DFC.doors[k].p_kind) && mu_ct_kind(k) >= 0) {
            return mu_ct_kind(k);
        }
    }
    return -1;
}

static int mu_ct_info(int ai, MuCtAi* out)
{
    memset(out, 0, sizeof *out);
    return ai > MU_CT_BEST && mu_phillip_menu(MU_CT_AI, ai, 0, out);
}

static int mu_ct_preset(int ai, MuCtPreset* out)
{
    memset(out, 0, sizeof *out);
    out->who = -1;
    return ai != 0 && mu_phillip_menu(MU_CT_PRESET, ai, 0, out);
}

static int mu_ct_becomes(int ai, int kind)   /* the fighter a port has with this choice */
{
    MuCtPreset p;
    MuCtAi a;
    if (mu_ct_preset(ai, &p)) {
        return p.who >= 0 ? p.who : kind;
    }
    return mu_ct_info(ai, &a) && a.who >= 0 && (kind < 0 || !(a.mask >> kind & 1)) ? a.who : kind;
}

/* The AI a choice wants for a match, and the one that would play now; 0 none. Asked of the host when one of them
 * changed: `slot`, 0-3 the ports, 4 the row under the ring. */
typedef struct MuCtMatch { int ai, kind, foe, want, now; u32 serial; } MuCtMatch;
static const MuCtMatch* mu_ct_match(int slot, int ai, int kind, int foe)
{
    static MuCtMatch kept[5];
    MuCtMatch* m = &kept[slot];
    if (m->serial != mu_ct_s.serial || m->ai != ai || m->kind != kind || m->foe != foe) {
        const int b = (kind & 255) | (foe + 1) << 8;
        m->serial = mu_ct_s.serial;
        m->ai = ai;
        m->kind = kind;
        m->foe = foe;
        m->want = kind < 0 ? 0 : mu_phillip_menu(MU_CT_WANT, ai, b, NULL);
        m->now = kind < 0 ? 0 : mu_phillip_menu(MU_CT_PICK, ai, b, NULL);
    }
    return m;
}

/* What a door says of its AI: 0 its name, 1 it can't play (Melee's CPU does), 2 the one it wants is downloading. */
static int mu_ct_look(int port, int* percent)
{
    const MuCtMatch* m = mu_ct_match(port, mu_ct_s.ai[port], mu_ct_kind(port), mu_ct_foe(port));
    MuCtAi a;
    const int known = mu_ct_info(m->want, &a);
    *percent = a.percent;
    if (mu_ct_s.room[port] & 1) {   /* a room's: the PC that will run him says */
        *percent = mu_ct_s.pct[port] > 0 ? mu_ct_s.pct[port] : 0;
        return m->kind < 0 || m->foe < 0 || mu_ct_s.pct[port] >= 100 ? 0 : mu_ct_s.pct[port] < 0 ? 1 : 2;
    }
    if (mu_ct_s.runs == 2) {
        return 1;
    }
    if (known && a.download > 0) {
        return 2;
    }
    if (m->kind < 0 || m->now != 0 || (mu_ct_s.server == 0 && mu_ct_s.refresh > 0)) {
        return 0;
    }
    return !known || a.download < 0;
}

/* Port i becomes fighter `kind`, its coin on the icon, as the select leaves a pick; costume -1: the first free one. */
static void mu_ct_fighter(int i, int kind, int costume)
{
    CSSDoor* door = &mnCharSel_803F0DFC.doors[i];
    struct CSSCharModel* coin = mnCharSel_804A0BD0[i];
    const int icon = mu_lobby_icon_of(kind);
    int k;
    if (icon >= CSS_NONE) {
        return;
    }
    mnCharSel_804D6CB0->vs.start.players[i].ckind = kind;
    door->sel_icon = (u8) icon;   /* 8025DB34 picks the first free costume for a new one */
    for (k = 0; k < 4; k++) {   /* somebody has it on */
        const CSSDoor* other = &mnCharSel_803F0DFC.doors[k];
        if (k != i && !CSS_CLOSED(other->p_kind) && other->sel_icon == icon && other->costume == costume) {
            costume = -1;
        }
    }
    if (costume >= 0) {
        door->sel_icon_prev = (u8) icon;
        door->costume = (u8) costume;
    }
    coin->x5 = 0;
    coin->x8 = coin->x10 = 3.4f + icons[icon].bound_l;
    coin->xC = coin->x14 = -3.0f + icons[icon].bound_u;
    mnCharSel_8025DB34((u8) i);
}

/* A port opens as a CPU: an AI for another fighter brings its own (as the AI page does on the Recomp). 1 when it did. */
static int mu_ct_brings(int i)
{
    MuCtAi a;
    MuCtPreset p;
    const int kind = mu_ct_kind(i);
    if (mu_ct_his(i) && mu_ct_preset(mu_ct_s.ai[i], &p) && p.who >= 0) {
        if (kind != p.who) {
            mu_ct_fighter(i, p.who, p.costume);
        }
        return 1;
    }
    if (!mu_ct_his(i) || !mu_ct_info(mu_ct_s.ai[i], &a) || a.who < 0) {
        return 0;
    }
    if (kind < 0 || !(a.mask >> kind & 1)) {
        mu_ct_fighter(i, a.who, -1);
    }
    return 1;
}

/* ---- The door's panel. */

/* "Phillip" in the panel's own letters: P and l are CPU Level's, i and p Handicap's, h its n with its d's stem. */
static void mu_ct_make_word(const u8* hand, const u8* cpu)
{
    static const struct { u8 cpu, from, w, to; } put[7] = {
        { 1, 13, 10, 0 }, { 0, 25, 8, 12 }, { 0, 49, 3, 23 }, { 1, 84, 4, 29 }, { 1, 84, 4, 35 }, { 0, 49, 3, 41 },
        { 0, 79, 9, 47 },
    };
    int k, x, y;
    memset(mu_ct_px, 0, sizeof mu_ct_px);
    for (k = 0; k < 7; k++) {
        const u8* src = put[k].cpu ? cpu : hand;
        for (x = 0; x < put[k].w; x++) {
            for (y = 0; y < 16; y++) {
                const int sx = put[k].from + x, dx = put[k].to + x;
                const u8 b = *mu_name_texel(src, sx, y);
                int v = (sx & 1) ? b & 15 : b >> 4;
                if (k == 1 && x < 3 && y < 12) {
                    const u8 d = *mu_name_texel(hand, 42 + x, y);
                    const int s = ((42 + x) & 1) ? d & 15 : d >> 4;
                    v = s > v ? s : v;
                }
                *mu_name_texel(mu_ct_px, dx, y) |= (u8) (v << ((dx & 1) ? 0 : 4));
            }
        }
    }
}

static void mu_ct_panels_find(void)
{
    const int two = gmMainLib_GetGameRules()->handicap != 0;   /* two rows: Handicap, CPU Level under it */
    int i, k;
    for (i = 0; i < 4; i++) {
        CSSDoor* door = &mnCharSel_803F0DFC.doors[i];
        HSD_JObj* j = NULL;
        HSD_DObj* d;
        DISC_PTR(struct HSD_ImageDesc)* table;
        mu_ct_panel[i] = mu_ct_knob[i] = NULL;
        mu_ct_word[i] = NULL;
        memset(mu_ct_bar[i], 0, sizeof mu_ct_bar[i]);
        lb_80011E24(mnCharSel_804D6CC0, &mu_ct_panel[i], door->slidername_joint, -1);
        lb_80011E24(mnCharSel_804D6CC0, &mu_ct_knob[i], two ? door->cpuslider2_joint : door->cpuslider_joint, -1);
        lb_80011E24(mnCharSel_804D6CC0, &j, door->slidername_joint + 1, -1);   /* the plate, the words, the bars */
        d = j != NULL ? HSD_JObjGetDObj(j) : NULL;
        for (k = 0; d != NULL; d = d->next, k++) {
            HSD_TObj* t = d->mobj != NULL ? d->mobj->tobj : NULL;
            if (k == 1 && t != NULL && !mu_ct_made) {
                table = (void*) t->imagetbl;
                if (table != NULL) {
                    const struct HSD_ImageDesc *h = DP(table[0]), *c = DP(table[1]);
                    if (h != NULL && c != NULL && h->format == GX_TF_I4 && c->format == GX_TF_I4 && h->width == 88 &&
                        c->width == 88 && h->height == 16 && c->height == 16)
                    {
                        mu_ct_make_word(DP(h->image_ptr), DP(c->image_ptr));
                        mu_ct_desc = *c;
                        DISC_SET(mu_ct_desc.image_ptr, mu_ct_px);
                        mu_ct_made = 1;
                    }
                }
            }
            if (k == (two ? 0 : 1)) {   /* two rows: the lower one's word is a draw of its own */
                mu_ct_word[i] = t;
                mu_ct_word_was[i] = t != NULL ? t->imagedesc : NULL;
            } else if (two ? k == 2 || k == 3 : k >= 2 && k <= 5) {
                mu_ct_bar[i][k - 2] = d;
            }
        }
    }
}

static void mu_ct_panel_anim(int i, f32 frame)
{
    HSD_ForeachAnim(mu_ct_panel[i], JOBJ_TYPE, ALL_TYPE_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF, frame);
}

/* After the menu's own animation, which puts CPU Level back while it runs (fn_8025F0E0). */
static void mu_ct_panels(void)
{
    const int two = gmMainLib_GetGameRules()->handicap != 0;
    int i, k;
    if (!mu_ct_on) {
        return;
    }
    for (i = 0; i < 4; i++) {
        CSSDoor* door = &mnCharSel_803F0DFC.doors[i];
        const int cpu = door->p_kind == 1, his = mu_ct_his(i);
        if (mu_ct_panel[i] == NULL) {
            continue;
        }
        if (!cpu) {
            mu_ct_shut[i] = 0;
            if (door->slideranim_timer == 0) {
                mu_ct_shown[i] = (u8) his;
            }
        } else if (!mu_ct_was_cpu[i] || (two && mu_ct_shown[i] != his)) {
            mu_ct_shown[i] = (u8) his;
        } else if (mu_ct_shut[i] != 0) {
            if (--mu_ct_shut[i] == 0) {   /* closed: open it as the new one, as the select opens it */
                mu_ct_shown[i] = (u8) his;
                mu_ct_panel_anim(i, 40.0f);
                door->slideranim_timer = 10;
            }
        } else if (mu_ct_shown[i] != his && door->slideranim_timer == 0) {
            mu_ct_shut[i] = 10;
            mu_ct_panel_anim(i, 50.0f);
        }
        mu_ct_was_cpu[i] = (u8) cpu;
        if (cpu && mu_ct_shut[i] == 0) {
            mu_ct_up[i] += mu_ct_up[i] < 10;
        } else {
            mu_ct_up[i] -= mu_ct_up[i] != 0;
        }
        if (mu_ct_word[i] != NULL && mu_ct_made) {
            struct HSD_ImageDesc* now = mu_ct_word[i]->imagedesc;
            if (mu_ct_shown[i] && now != &mu_ct_desc) {
                mu_ct_word[i]->imagedesc = &mu_ct_desc;
            } else if (!mu_ct_shown[i] && now == &mu_ct_desc) {
                DISC_PTR(struct HSD_ImageDesc)* table = (void*) mu_ct_word[i]->imagetbl;
                mu_ct_word[i]->imagedesc = table != NULL ? DP(table[1]) : mu_ct_word_was[i];
            }
        }
        for (k = 0; k < 4; k++) {
            if (mu_ct_bar[i][k] != NULL) {
                if (mu_ct_shown[i]) {
                    HSD_DObjSetFlags(mu_ct_bar[i][k], DOBJ_HIDDEN);
                } else {
                    HSD_DObjClearFlags(mu_ct_bar[i][k], DOBJ_HIDDEN);
                }
            }
        }
        if (mu_ct_knob[i] != NULL) {
            if (mu_ct_shown[i]) {
                HSD_JObjSetFlags(mu_ct_knob[i], JOBJ_HIDDEN);
            } else {
                HSD_JObjClearFlags(mu_ct_knob[i], JOBJ_HIDDEN);
            }
        }
    }
}

/* ---- Words. */

static HSD_Text* mu_ct_text_new(f32 sx, f32 sy, f32 w, int align)
{
    HSD_Text* t = mu_mode_text_px(sx, sy, w, align);
    t->font_size.x = MU_CT_PX_X * sx;
    t->pos_x = -320.0f * MU_CT_PX_X;
    return t;
}

/* Letters the font has: the rest as a dash. The encoder takes ASCII letters, digits and a few signs; its other signs are
 * written as the font's own pairs (lbl_8040C8C0). */
static void mu_ct_safe(char* out, int size, const char* in)
{
    int n = 0;
    for (; *in != 0 && n < size - 3; in++) {
        const char c = *in;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || strchr(" ,\"'-.:", c)) {
            out[n++] = c;
        } else if ((u8) c >= 0x81 && in[1] != 0) {   /* a pair already */
            out[n++] = c;
            out[n++] = *++in;
        } else {
            static const struct { char is; u8 pair; } signs[] = {
                { '&', 0x95 }, { '/', 0x5E }, { '(', 0x69 }, { ')', 0x6A }, { '+', 0x7B }, { '!', 0x49 }, { '_', 0x51 },
                { '#', 0x94 }, { '%', 0x93 }, { '?', 0x48 },
            };
            u32 k;
            for (k = 0; k < sizeof signs / sizeof signs[0] && signs[k].is != c; k++) {
            }
            if (k < sizeof signs / sizeof signs[0]) {
                out[n++] = (char) 0x81;
                out[n++] = (char) signs[k].pair;
            } else {
                out[n++] = '-';
            }
        }
    }
    out[n] = 0;
}

static void mu_ct_put(HSD_Text* t, f32 x, f32 y, const char* s, const GXColor* c)   /* its capitals' middle at y */
{
    GXColor col = *c;
    char safe[128];
    int k;
    mu_ct_safe(safe, sizeof safe, s);
    k = HSD_SisLib_803A6B98(t, x * MU_CT_PX_X / t->font_size.x, y * MU_MODE_PX / t->font_size.y - 15.1f, "%s", safe);
    HSD_SisLib_803A74F0(t, k, &col);
}

static void mu_ct_say(int kind, f32 x, f32 y, const char* s, const GXColor* c)
{
    if (mu_ct_text[kind] != NULL && s[0] != 0) {
        mu_ct_put(mu_ct_text[kind], x, y, s, c);
    }
}

static const char* mu_ct_called(int ai, char* buf, int size)
{
    MuCtAi a;
    MuCtPreset p;
    if (ai < 0) {
        return ai == MU_CT_ONE ? "Pick one AI" : ai == MU_CT_GET_MORE ? "Download more" : "Refresh list";
    }
    snprintf(buf, (size_t) size, "%s", mu_ct_preset(ai, &p) ? p.name : mu_ct_info(ai, &a) ? a.label : "-");
    return buf;
}

/* The AI's name on the door, under Phillip. */
static void mu_ct_names(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        HSD_Text* t = mu_ct_name[i];
        char buf[48];
        const char* s;
        int look, percent;
        if (t == NULL) {
            continue;
        }
        if (!mu_ct_shown[i] || mu_ct_up[i] <= 5 || !mu_ct_s.ready) {
            t->hidden = 1;
            continue;
        }
        if (mu_ct_s.ai[i] != 0) {   /* while it closes for another answer: what it said */
            look = mu_ct_look(i, &percent);
            if (look == 1) {
                snprintf(buf, sizeof buf, "No AI: Level %d CPU", mnCharSel_804D6CB0->vs.start.players[i].cpu_level);
                s = buf;
            } else {
                s = mu_ct_called(mu_ct_s.ai[i], buf, sizeof buf);
            }
            if (look == 2) {   /* "Auto  43/100" */
                char name[40];
                snprintf(name, sizeof name, "%s", s);
                snprintf(buf, sizeof buf, "%s  %d/100", name, percent);
                s = buf;
            }
            if (strcmp(s, mu_ct_name_is[i]) != 0 || look != mu_ct_name_look[i]) {
                snprintf(mu_ct_name_is[i], sizeof mu_ct_name_is[i], "%s", s);
                mu_ct_name_look[i] = (u8) look;
                HSD_SisLib_803A7664(t);
                mu_ct_put(t, MU_CT_CX(i) - 52.0f + mu_ps_cut * 0.5f / MU_CT_PX_X, 380.0f, s,
                          look == 1 ? &mu_ct_red : look == 2 ? &mu_ct_green : &mu_ct_gold);
            }
        }
        t->pos_y = (-240.0f + 3.0f * (f32) (10 - mu_ct_up[i])) * MU_MODE_PX;
        t->text_color.a = t->active_color.a = (u8) (51 * (mu_ct_up[i] - 5) * (10 - mu_lobby_win_t[i]) / 10);
        t->hidden = mu_lobby_win_t[i] >= 10;   /* behind the door's box (PLAYER IS ADJUSTING CPU) it fades out */
    }
}

/* ---- What it reads from the disc, as the select loads. */

/* The picture the stock icons' joint shows now, copied. */
static int mu_ct_icon_copy(HSD_JObj* j, MuSfxWord* w)
{
    const HSD_DObj* d = HSD_JObjGetDObj(j);
    const HSD_TObj* t = d != NULL && d->mobj != NULL ? d->mobj->tobj : NULL;
    const struct HSD_ImageDesc* im = t != NULL ? t->imagedesc : NULL;
    const HSD_Tlut* lut;
    u32 size;
    if (im == NULL || DP(im->image_ptr) == NULL || im->width > 64 || im->height > 64) {
        return 0;
    }
    size = GXGetTexBufferSize(im->width, im->height, im->format, GX_FALSE, 0);
    w->img = HSD_MemAlloc((ssize_t) size);
    if (w->img == NULL) {
        return -1;
    }
    memcpy(w->img, DP(im->image_ptr), size);
    w->w = im->width;
    w->h = im->height;
    w->fmt = (u8) im->format;
    lut = t->tluttbl != NULL && t->tlut_no != 0xFFFF ? t->tluttbl[t->tlut_no] : t->tlut;   /* the frame's own */
    if (lut != NULL && lut->lut != NULL) {
        const u32 lut_size = (u32) lut->n_entries * 2;
        w->lut = HSD_MemAlloc((ssize_t) ((lut_size + 31) & ~31u));
        if (w->lut == NULL) {
            HSD_Free(w->img);
            w->img = NULL;
            return -1;
        }
        memcpy(w->lut, lut->lut, lut_size);
        w->n = lut->n_entries;
        w->lut_fmt = (u8) lut->fmt;
    }
    return 1;
}

/* The fighters' stock icons, the select's first costume of each (IfAll.dat Stc_scemdls: a frame a fighter). */
static void mu_ct_icons_load(void)
{
    HSD_Archive* ar = NULL;
    const bool kept = lbArchive_80016F80(&ar, "IfAll");
    DISC_PTR(DynamicModelDesc)* list = ar != NULL ? HSD_ArchiveGetPublicAddress(ar, "Stc_scemdls") : NULL;
    const DynamicModelDesc* md = list != NULL ? DP(list[0]) : NULL;
    HSD_JObj* root = md != NULL && DP(md->joint) != NULL ? HSD_JObjLoadJoint(DP(md->joint)) : NULL;
    int i, got = 0;
    if (root != NULL && root->child != NULL && DP(md->matanims) != NULL) {
        HSD_JObj* j = root->child;
        HSD_JObjAddAnimAll(root, NULL, DP(DP(md->matanims)[0]), NULL);
        for (i = 0; i < CKind_Playable_Count; i++) {
            int copied;
            HSD_JObjReqAnimAll(root, gm_80168B34(i, i == CKind_Seak ? Ft_Kind_Seak : 0, 0));
            HSD_JObjAnimAll(root);
            copied = mu_ct_icon_copy(j, &mu_ct_icon[i]);
            if (copied < 0) {
                break;
            }
            got += copied;
        }
        for (i = 0; i < 2 * MU_ZS_COSTUMES && mu_lobby_on; i++) {
            const int sheik = i >= MU_ZS_COSTUMES;
            HSD_JObjReqAnimAll(root, gm_80168B34(sheik ? CKind_Seak : CKind_Zelda, sheik ? Ft_Kind_Seak : Ft_Kind_Zelda, i % MU_ZS_COSTUMES));
            HSD_JObjAnimAll(root);
            if (mu_ct_icon_copy(j, &mu_zs_icon[sheik][i % MU_ZS_COSTUMES]) < 0) {
                break;
            }
        }
    }
    if (root != NULL) {
        HSD_JObjRemoveAll(root);
    }
    if (ar != NULL && !kept) {
        lbArchive_80016EFC(ar);
    }
    OSReport("select: cpu type: %d icons\n", got);
}

static void mu_ct_free(void)   /* the select is left */
{
    int i;
    for (i = 0; i < CKind_Playable_Count; i++) {
        if (mu_ct_icon[i].img != NULL) {
            HSD_Free(mu_ct_icon[i].img);
        }
        if (mu_ct_icon[i].lut != NULL) {
            HSD_Free(mu_ct_icon[i].lut);
        }
    }
    memset(mu_ct_icon, 0, sizeof mu_ct_icon);
    for (i = 0; i < 2 * MU_ZS_COSTUMES; i++) {
        MuSfxWord* w = &mu_zs_icon[i / MU_ZS_COSTUMES][i % MU_ZS_COSTUMES];
        if (w->img != NULL) {
            HSD_Free(w->img);
        }
        if (w->lut != NULL) {
            HSD_Free(w->lut);
        }
    }
    memset(mu_zs_icon, 0, sizeof mu_zs_icon);
    mu_ct_on = mu_ct_open = 0;
}

/* ---- Drawing. */

static void mu_ct_rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 r, f32 g, f32 b, f32 a)
{
    mu_mode_look(MU_ML_FLAT, r, g, b, a);
    mu_mode_quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
}

static void mu_ct_line(f32 x0, f32 y, f32 x1, f32 a)
{
    mu_ct_rect(x0, y, x1, y + 1.0f, 0.6f, 0.6f, 0.64f, 0.8f * a);
}

static void mu_ct_word_in(const MuSfxWord* w, f32 x, f32 y, f32 w_, f32 h_, f32 lit, f32 a)   /* its top left and size */
{
    GXTexObj tex;
    if (w == NULL || w->img == NULL) {
        return;
    }
    if (w->lut != NULL) {
        GXTlutObj tl;
        GXInitTlutObj(&tl, w->lut, (GXTlutFmt) w->lut_fmt, w->n);
        GXLoadTlut(&tl, GX_TLUT0);
        GXInitTexObjCI(&tex, w->img, w->w, w->h, (GXTexFmt) w->fmt, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    } else {
        GXInitTexObj(&tex, w->img, w->w, w->h, (GXTexFmt) w->fmt, GX_CLAMP, GX_CLAMP, GX_FALSE);
    }
    GXLoadTexObj(&tex, GX_TEXMAP0);
    mu_mode_look(MU_ML_BOTH, lit, lit, lit, a);
    mu_mode_quad(x, y, x + w_, y + h_, 0.0f, 0.0f, 1.0f, 1.0f);
}

static void mu_ct_icon_in(int kind, f32 x, f32 y, f32 w_, f32 h_, f32 a)
{
    mu_ct_word_in(kind >= 0 && kind < CKind_Playable_Count ? &mu_ct_icon[kind] : NULL, x, y, w_, h_, 1.0f, a);
}

static void mu_ct_icon_at(int kind, f32 x, f32 y, f32 size, f32 a)
{
    mu_ct_icon_in(kind, x, y, size, size, a);
}

static void mu_ct_icon_draw(int kind, f32 x, f32 y, f32 a)   /* a list's: y its middle */
{
    mu_ct_icon_at(kind, x, y - 10.0f, 20.0f, a);
}

static void mu_ct_box(int page, f32* b)
{
    const f32 h = page == MU_CT_TYPE ? 26.0f + 2.0f * 25.0f : page == MU_CT_PHILLIP ? 158.0f : 34.0f + 25.0f * MU_CT_ROWS;
    const f32 more = page >= MU_CT_PRESETS ? MU_CT_MORE : 0.0f, cx = MU_CT_CX(mu_ct_port);
    b[0] = cx - MU_CT_W * 0.5f - (mu_ct_port < 2 ? 0.0f : more);
    b[1] = MU_CT_MID - h * 0.5f;
    b[2] = cx + MU_CT_W * 0.5f + (mu_ct_port < 2 ? more : 0.0f);
    b[3] = MU_CT_MID + h * 0.5f;
}

static void mu_ct_box_now(f32* b)
{
    const f32 e = mu_ct_turned ? mu_mode_ease((f32) mu_ct_k / 9.0f) : 1.0f;
    int i;
    for (i = 0; i < 4; i++) {
        b[i] = mu_ct_from[i] + (mu_ct_to[i] - mu_ct_from[i]) * e;
    }
}

static f32 mu_ct_alpha(void)   /* what is in the window */
{
    const f32 in = mu_mode_ease((f32) (mu_ct_t - 9) / 6.0f);
    const f32 page = !mu_ct_turned ? 1.0f : mu_ct_k < 0 ? (f32) -mu_ct_k / 5.0f : mu_ct_k < 9 ? 0.0f
                                          : mu_mode_ease((f32) (mu_ct_k - 9) / 6.0f);
    return in < page ? in : page;
}

static const s32* mu_ct_list_of(int page, int* n)
{
    *n = page == MU_CT_SHOP ? mu_ct_shop_n : page == MU_CT_MINE ? mu_ct_mine_n : mu_ct_pre_n;
    return page == MU_CT_SHOP ? mu_ct_shop : page == MU_CT_MINE ? mu_ct_mine : mu_ct_pre;
}

static void mu_ct_bar_draw(int percent, f32 x, f32 m, f32 w, f32 a)   /* a download's; m its middle */
{
    const f32 x1 = x + w - 36.0f;
    mu_ct_rect(x, m - 4.0f, x1, m + 4.0f, 0.6f, 0.6f, 0.64f, 0.8f * a);
    mu_ct_rect(x + 1.0f, m - 3.0f, x1 - 1.0f, m + 3.0f, 0.05f, 0.05f, 0.07f, a);
    mu_ct_rect(x + 1.0f, m - 3.0f, x + 1.0f + (x1 - x - 2.0f) * (f32) percent / 100.0f, m + 3.0f, 0.2745f, 0.8627f, 0.2745f, a);
}

/* The row under the ring's preset for the match there would be. */
static const MuCtMatch* mu_ct_match_at(int ai)
{
    return mu_ct_match(4, ai, mu_ct_becomes(ai, mu_ct_kind(mu_ct_port)), mu_ct_foe(mu_ct_port));
}

static int mu_ct_own_name(void)   /* a pro plays like himself */
{
    MuCtPreset p;
    return mu_ct_preset(mu_ct_ai, &p) && p.kind == MU_CT_PRO;
}

static void mu_ct_draw_window(void)
{
    const f32 u = mu_ct_t >= 9 ? 1.0f : (f32) mu_ct_t / 9.0f;
    const MuCtView* v = &mu_ct_view;
    f32 b[4], a;
    int i, k;
    if (mu_ct_warm != 0) {   /* each kind of draw once, unseen, as the select starts (mu_mode_top_draw) */
        mu_ct_warm--;
        for (k = MU_ML_FLAT; k <= MU_ML_BOTH; k++) {
            if (mu_mode_use(MU_MP_PLATE)) {
                mu_mode_look(k, 0.0f, 0.0f, 0.0f, 0.0f);
                mu_mode_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
            }
        }
        if (!mu_ct_open || mu_ct_t == 0) {
            return;
        }
    }
    {   /* everything but its port goes dark, past a wide picture's sides too */
        const f32 l = MU_CT_CX(mu_ct_port) - 73.0f, r = MU_CT_CX(mu_ct_port) + 69.0f, d = 0.66f * u;
        mu_ct_rect(-240.0f, -40.0f, 880.0f, 256.0f, 0.0f, 0.0f, 0.0f, d);
        mu_ct_rect(-240.0f, 256.0f, l, 452.0f, 0.0f, 0.0f, 0.0f, d);
        mu_ct_rect(r, 256.0f, 880.0f, 452.0f, 0.0f, 0.0f, 0.0f, d);
        mu_ct_rect(-240.0f, 452.0f, 880.0f, 520.0f, 0.0f, 0.0f, 0.0f, d);
    }
    mu_ct_box_now(b);
    {
        const f32 h = (b[3] - b[1]) * 0.5f * u, m = (b[1] + b[3]) * 0.5f;
        if (h > 4.0f) {
            mu_ct_rect(b[0] + 3.0f, m - h + 3.0f, b[2] - 3.0f, m + h - 3.0f, 0.04f, 0.04f, 0.05f, u);
        }
    }
    if (mu_mode_use(MU_MP_FRAME)) {   /* as mu_mode_draw's */
        const f32 e = 0.8f / MU_MODE_TPX, mid = (b[1] + b[3]) * 0.5f;
        const f32 half = ((b[3] - b[1]) * 0.5f - 8.2f) * (u < 0.02f ? 0.02f : u);
        const f32 xs[4] = { b[0], b[0] + e, b[2] - e, b[2] };
        const f32 ys[4] = { mid - half - e, mid - half, mid + half, mid + half + e };
        static const f32 us[4] = { 0.0f, 0.5f, 1.5f, 2.0f }, vs[4] = { -1.0f, -0.5f, 0.5f, 1.0f };
        int x, y;
        mu_mode_look(MU_ML_BOTH, 0.812f, 0.798f, 0.8f, 1.0f);
        for (y = 0; y < 3; y++) {
            for (x = 0; x < 3; x++) {
                mu_mode_quad(xs[x], ys[y], xs[x + 1], ys[y + 1], us[x], vs[y], us[x + 1], vs[y + 1]);
            }
        }
    }
    a = mu_ct_alpha();
    if (a > 0.0f) {
        const f32 y = b[1], rx = b[0] + 6.0f, rw = MU_CT_W - 12.0f;
        mu_ct_rect(b[0] + 10.0f, y + 21.0f, b[2] - 10.0f, y + 22.2f, 0.6f, 0.6f, 0.64f, 0.8f * a);
        if (v->page == MU_CT_TYPE) {
            for (i = 0; i < 2; i++) {
                mu_mode_row(rx, y + 36.5f + 24.5f * (f32) i, rw, 0.66f, v->sel == i, 0.0f, 0.0f, a);
            }
        } else if (v->page == MU_CT_PHILLIP) {
            for (i = 0; i < 2; i++) {
                const f32 ry = y + 51.0f + 42.0f * (f32) i;
                mu_mode_row(rx, ry, rw, 0.66f, v->sel == i, 22.0f, rw - 34.0f, a);
                for (k = 0; k < 2 && v->sel == i && !(i == 1 && mu_ct_own_name()); k++) {
                    const f32 x = k ? rx + rw - 28.0f : rx + 15.0f, hw = 0.6f / MU_MODE_TPX, hh = 1.0f / MU_MODE_TPX;
                    if (mu_mode_use(k ? MU_MP_RIGHT : MU_MP_LEFT)) {
                        if (mu_ct_hit[k] == 0 && mu_ct_lit < 20) {
                            mu_mode_look(MU_ML_BOTH, 1.0f, 0.797f, 0.0f, a);
                        } else {
                            mu_mode_look(MU_ML_BOTH, 0.578f, 0.523f, 0.418f, a);
                        }
                        mu_mode_quad(x - hw, ry - hh, x + hw, ry + hh, (f32) k, (f32) k, 1.0f - k, 1.0f - k);
                    }
                }
            }
            mu_mode_row(rx, y + 123.0f, rw, 0.66f, v->sel == 2, 0.0f, 0.0f, a);
        } else {
            const int S = MU_CT_ROWS - 1;
            const f32 X = MU_CT_CX(mu_ct_port) - MU_CT_W * 0.5f, R = X + MU_CT_W;
            const f32 x = mu_ct_port < 2 ? R + 6.0f : b[0] + 10.0f, w = MU_CT_MORE - 16.0f, y0 = y + 24.0f;
            const s32* l;
            MuCtAi ai;
            MuCtPreset p;
            int n, at;
            l = mu_ct_list_of(v->page, &n);
            n--;
            for (i = 0; i < S && v->top + i < n; i++) {
                mu_mode_row(X + 6.0f, y + 40.0f + 25.0f * (f32) i, MU_CT_W - 14.0f, 0.66f, v->sel == v->top + i, 0.0f, 0.0f, a);
            }
            mu_ct_line(X + 10.0f, y + 27.0f + 25.0f * (f32) S, R - 12.0f, a);
            mu_mode_row(X + 6.0f, y + 41.5f + 25.0f * (f32) S, MU_CT_W - 14.0f, 0.66f, v->sel == n, 0.0f, 0.0f, a);
            if (n > S) {
                const f32 t = y + 29.0f, h = 25.0f * (f32) S - 3.0f;
                const f32 all = h * (f32) S / (f32) n, len = all > 8.0f ? all : 8.0f;   /* to be seen in a list of 188 */
                const f32 o = (h - len) * (f32) v->top / (f32) (n - S);
                mu_ct_rect(R - 5.0f, t, R - 3.0f, t + h, 0.25f, 0.25f, 0.28f, a);
                mu_ct_rect(R - 5.0f, t + o, R - 3.0f, t + o + len, 0.78f, 0.78f, 0.82f, a);
            }
            /* What the row under the ring is: its lines, its fighters' icons, a download's bar. */
            mu_ct_line(x, y0 + 28.0f, x + w, a);
            at = v->sel <= n ? l[v->sel] : 0;
            mu_ct_line(x, b[3] - 25.0f, x + w, a);
            if (mu_ct_preset(at, &p)) {
                mu_ct_line(x, y0 + 80.0f, x + w, a);
                if (p.who >= 0) {
                    mu_ct_icon_draw(p.who, x, y0 + 15.0f, a);
                }
                if (mu_ct_info(mu_ct_match_at(at)->want, &ai) && ai.download > 0) {
                    mu_ct_bar_draw(ai.percent, x, y0 + 121.0f, w, a);
                }
            } else if (mu_ct_info(at, &ai)) {
                if (ai.single) {
                    mu_ct_icon_draw(ai.who, x, y0 + 15.0f, a);
                    if (ai.foe >= 0) {
                        mu_ct_icon_draw(ai.foe, x + 23.0f, y0 + 15.0f, a);
                    }
                }
                if (ai.download > 0) {
                    mu_ct_bar_draw(ai.percent, x, b[3] - 13.0f, w, a);
                }
            }
        }
    }
}

static void mu_ct_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) gobj;
    if (pass != 2 || (mu_ct_warm == 0 && (!mu_ct_open || mu_ct_t == 0))) {
        return;
    }
    mu_mode_gx();
    mu_mode_px_x = MU_CT_PX_X;
    mu_ct_draw_window();
    mu_mode_px_x = MU_MODE_PX;
    HSD_StateInvalidate(-1);
}

/* ---- The texts of the page, written again when something they say changes. */

/* No AI for the fighter: there is none, or the server's list isn't here to say. */
static const char* mu_ct_no_ai(const char* who, char* buf, int size)
{
    if (mu_ct_s.server == 0) {
        return mu_ct_s.refresh > 0 ? "Checking the server..." : "Couldn't reach the server.";
    }
    snprintf(buf, (size_t) size, "No AI plays %s", who);
    return buf;
}

static void mu_ct_details(int at, f32 x, f32 y0, f32 y1)
{
    char buf[96], name[48];
    MuCtAi a;
    const int kind = mu_ct_kind(mu_ct_port);
    const char* who = kind >= 0 ? gm_80160980((u8) kind) : NULL;
    const f32 w = MU_CT_MORE - 16.0f;
    int i;
    MuCtPreset p;
    if (mu_ct_preset(at, &p)) {
        static const char* const says[4][3] = {
            { "Phillip's strongest AI for", "each match. It changes with", "who is being fought." },
            { "One AI for every opponent,", "", "Plays 18 fighters." },
            { "Learned from human matches", "only. Much weaker than Auto.", "" },
            { "", "with AIs from Melee", "Unlocked and Phillip." },
        };
        const MuCtMatch* m = mu_ct_match_at(at);
        const int known = mu_ct_info(m->want, &a);
        who = m->kind >= 0 ? gm_80160980((u8) m->kind) : NULL;
        mu_ct_say(MU_CX_HEAD, x + (p.who >= 0 ? 26.0f : 3.0f), y0 + 15.0f, p.name, &mu_ct_white);
        for (i = 0; i < 3; i++) {
            const char* s = says[p.kind & 3][i];
            if (p.kind == MU_CT_LEVEL && i == 1) {
                snprintf(buf, sizeof buf, "as strong as a %s player.", p.name);
                s = buf;
            } else if (p.kind == MU_CT_PRO && i == 0) {
                snprintf(buf, sizeof buf, "%s played like %s,", who != NULL ? who : "", p.name);
                s = buf;
            }
            mu_ct_say(MU_CX_SAY, x, y0 + 39.0f + 15.0f * (f32) i, s, &mu_ct_white);
        }
        if (who == NULL) {
            mu_ct_say(MU_CX_SAY, x, y0 + 91.0f, "No fighter picked yet.", &mu_ct_soft);
            mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, mu_ct_ai == at ? "Chosen" : "A - Use it", &mu_ct_gold);
            return;
        }
        if (m->foe >= 0) {
            snprintf(buf, sizeof buf, "%s against ", who);   /* (two of the game's names: its buffer may be one) */
            strncat(buf, gm_80160980((u8) m->foe), sizeof buf - strlen(buf) - 2);
            strcat(buf, ":");
        } else {
            snprintf(buf, sizeof buf, "%s:", who);
        }
        mu_ct_say(MU_CX_SAY, x, y0 + 91.0f, buf, &mu_ct_soft);
        if (known) {
            snprintf(buf, sizeof buf, a.version[0] && strstr(a.label, a.version) == NULL ? "%s, %s" : "%s", a.label, a.version);
            mu_ct_say(MU_CX_SAY, x, y0 + 106.0f, buf, &mu_ct_gold);
            if (a.download > 0) {
                snprintf(buf, sizeof buf, a.download == 1 ? "Next" : "%d/100", a.percent);
                mu_ct_say(MU_CX_PCT, x + w, y0 + 121.0f, buf, &mu_ct_white);
            } else if (a.download < 0) {
                mu_ct_say(MU_CX_SAY, x, y0 + 121.0f, "Download failed", &mu_ct_red);
            } else if (a.here) {
                mu_ct_say(MU_CX_SAY, x, y0 + 121.0f, "Downloaded", &mu_ct_soft);
            } else {
                snprintf(buf, sizeof buf, "Downloads by itself, %d MB", a.mb);
                mu_ct_say(MU_CX_SAY, x, y0 + 121.0f, buf, &mu_ct_soft);
            }
        } else {
            mu_ct_say(MU_CX_SAY, x, y0 + 106.0f, mu_ct_no_ai(who, buf, sizeof buf), mu_ct_s.refresh > 0 ? &mu_ct_soft : &mu_ct_red);
        }
        if (mu_ct_ai == at) {
            mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "Chosen", &mu_ct_gold);
        } else if (known && m->kind != kind) {
            snprintf(buf, sizeof buf, "A - Use it: port becomes %s", gm_80160980((u8) m->kind));
            mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, buf, &mu_ct_gold);
        } else if (known) {
            mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "A - Use it", &mu_ct_gold);
        }
        return;
    }
    if (at == MU_CT_ONE) {
        mu_ct_say(MU_CX_HEAD, x + 3.0f, y0 + 15.0f, "Pick one AI", &mu_ct_white);
        mu_ct_say(MU_CX_SAY, x, y0 + 41.0f, "The same AI every match,", &mu_ct_white);
        mu_ct_say(MU_CX_SAY, x, y0 + 57.0f, "whoever is being fought.", &mu_ct_white);
        snprintf(buf, sizeof buf, "%d downloaded, %d on the server", mu_ct_s.here, mu_ct_s.server);
        mu_ct_say(MU_CX_SAY, x, y0 + 82.0f, buf, &mu_ct_soft);
        mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "A - Show them", &mu_ct_gold);
        return;
    }
    if (at == MU_CT_GET_MORE || at == MU_CT_AGAIN) {
        const int left = mu_ct_s.server - mu_ct_s.here;
        mu_ct_say(MU_CX_HEAD, x + 3.0f, y0 + 15.0f, mu_ct_called(at, name, sizeof name), &mu_ct_white);
        if (mu_ct_s.refresh > 0) {
            mu_ct_say(MU_CX_SAY, x, y0 + 42.0f, "Checking the server...", &mu_ct_white);
        } else if (mu_ct_s.refresh < 0) {
            mu_ct_say(MU_CX_SAY, x, y0 + 42.0f, "Couldn't reach the server.", &mu_ct_red);
            if (mu_ct_s.server > 0) {
                mu_ct_say(MU_CX_SAY, x, y0 + 58.0f, "This is the last list it sent.", &mu_ct_white);
            }
        } else if (mu_ct_s.server == 0) {
            mu_ct_say(MU_CX_SAY, x, y0 + 42.0f, "The server's list isn't here yet.", &mu_ct_white);
        } else if (left <= 0) {
            mu_ct_say(MU_CX_SAY, x, y0 + 42.0f, "You have every AI there is.", &mu_ct_white);
        } else {
            static s32 others[MU_CT_LIST];
            const int n = mu_phillip_menu(MU_CT_LIST_OP, 1, kind, others);
            int own = 0;
            for (i = 0; i < n && kind >= 0; i++) {   /* the fighter's come first */
                if (!mu_ct_info(others[i], &a) || !(a.mask >> kind & 1)) {
                    break;
                }
                own++;
            }
            snprintf(buf, sizeof buf, "%d more on Phillip's server%s", left, who != NULL ? "," : ".");
            mu_ct_say(MU_CX_SAY, x, y0 + 42.0f, buf, &mu_ct_white);
            if (who != NULL) {
                if (own != 0) {
                    snprintf(buf, sizeof buf, "%d of them for %s.", own, who);
                } else {
                    snprintf(buf, sizeof buf, "none of them for %s.", who);
                }
                mu_ct_say(MU_CX_SAY, x, y0 + 58.0f, buf, &mu_ct_white);
            }
        }
        if (mu_ct_s.date[0] != 0) {
            snprintf(buf, sizeof buf, "List from %s", mu_ct_s.date);
            mu_ct_say(MU_CX_SAY, x, y0 + 82.0f, buf, &mu_ct_soft);
        }
        if (mu_ct_s.refresh <= 0) {
            mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, at == MU_CT_GET_MORE ? "A - Show them" : "A - Check for new ones", &mu_ct_gold);
        }
        return;
    }
    if (!mu_ct_info(at, &a)) {
        return;
    }
    {
        const f32 q = x + (a.single ? a.foe >= 0 ? 46.0f : 23.0f : 0.0f) + 3.0f;
        if (mu_ct_text[MU_CX_HEAD] != NULL) {
            mu_ct_text[MU_CX_HEAD]->box_size_x = (x + w - q) / mu_ct_kinds[MU_CX_HEAD].sx;
        }
        mu_ct_say(MU_CX_HEAD, q, y0 + 15.0f, a.label, &mu_ct_white);
    }
    {
        static const char* const keys[6] = { "Plays", "Against", "Learned from", "Can play like", "Delay", "Version" };
        for (i = 0; i < 6; i++) {
            const f32 y = y0 + 40.0f + 15.6f * (f32) i;
            const char* s = buf;
            mu_ct_say(MU_CX_KEY, x, y, i == 5 && a.version[0] == 0 ? "Size" : keys[i], &mu_ct_soft);
            switch (i) {
            case 0: s = a.plays; break;
            case 1: s = a.against; break;
            case 2: s = a.learned; break;
            case 3:
                if (a.likes < 0) {
                    s = "Known once here";
                } else if (a.likes == 0) {
                    s = "Only itself";
                } else {
                    snprintf(buf, sizeof buf, "%d player%s", a.likes, a.likes == 1 ? "" : "s");
                }
                break;
            case 4: snprintf(buf, sizeof buf, "%d frames", a.delay); break;
            case 5: snprintf(buf, sizeof buf, "%s%s%d MB", a.version, a.version[0] != 0 ? ", " : "", a.mb); break;
            }
            mu_ct_say(MU_CX_FACT, x + 88.0f, y, s, &mu_ct_white);
        }
    }
    if (a.download > 0) {
        snprintf(buf, sizeof buf, a.download == 1 ? "Next" : "%d/100", a.percent);
        mu_ct_say(MU_CX_PCT, x + w, y1 - 13.0f, buf, &mu_ct_white);
    } else if (a.download < 0) {
        mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "Download failed. A - Try again", &mu_ct_red);
    } else if (!a.here) {
        mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "A - Download", &mu_ct_gold);
    } else if (mu_ct_ai == at) {
        mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "Chosen", &mu_ct_gold);
    } else if (kind >= 0 && a.who >= 0 && !(a.mask >> kind & 1)) {
        snprintf(buf, sizeof buf, "A - Use it: port becomes %s", gm_80160980((u8) a.who));
        mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, buf, &mu_ct_gold);
    } else {
        mu_ct_say(MU_CX_SAY, x, y1 - 13.0f, "A - Use it", &mu_ct_gold);
    }
}

static void mu_ct_write(void)
{
    static const char* const titles[5] = { "CPU TYPE", "PHILLIP", "PRESETS", "YOUR PHILLIP AIS", "DOWNLOAD AIS" };
    const MuCtView* v = &mu_ct_view;
    char buf[96];
    f32 b[4];
    int i;
    for (i = 0; i < MU_CX_N; i++) {
        if (mu_ct_text[i] != NULL) {
            HSD_SisLib_803A7664(mu_ct_text[i]);
        }
    }
    if (mu_ct_text[MU_CX_HEAD] != NULL) {
        mu_ct_text[MU_CX_HEAD]->box_size_x = mu_ct_kinds[MU_CX_HEAD].w / mu_ct_kinds[MU_CX_HEAD].sx;
    }
    mu_ct_box(v->page, b);
    mu_ct_say(MU_CX_TITLE, b[0] + 12.0f, b[1] + 12.0f, titles[v->page], &mu_ct_head);
    if (v->page == MU_CT_TYPE) {
        mu_ct_say(MU_CX_ROW, b[0] + 21.0f, b[1] + 36.5f, "Melee CPU", v->sel == 0 ? &mu_ct_white : &mu_ct_soft);
        mu_ct_say(MU_CX_ROW, b[0] + 21.0f, b[1] + 61.0f, "Phillip", v->sel == 1 ? &mu_ct_white : &mu_ct_soft);
    } else if (v->page == MU_CT_PHILLIP) {
        const f32 rx = b[0] + 6.0f, rw = MU_CT_W - 12.0f, mid = rx + 26.0f + (rw - 64.0f) * 0.5f;
        const int kind = mu_ct_kind(mu_ct_port);
        const int to = mu_ct_becomes(mu_ct_ai, kind);
        const MuCtMatch* m = mu_ct_match_at(mu_ct_ai);
        const int own = mu_ct_own_name();
        char his[48];
        MuCtAi a;
        mu_ct_say(MU_CX_LABEL, rx + 6.0f, b[1] + 32.0f, "AI", v->sel == 0 ? &mu_ct_white : &mu_ct_soft);
        mu_ct_say(MU_CX_VALUE, mid, b[1] + 51.0f, mu_ct_called(mu_ct_ai, buf, sizeof buf), v->sel == 0 ? &mu_ct_white : &mu_ct_soft);
        mu_ct_say(MU_CX_LABEL, rx + 6.0f, b[1] + 74.0f, "Plays like", v->sel == 1 ? &mu_ct_white : &mu_ct_soft);
        mu_ct_say(MU_CX_VALUE, mid, b[1] + 93.0f, own ? mu_ct_called(mu_ct_ai, his, sizeof his) : mu_ct_like[0] != 0 ? mu_ct_like : "Its default",
                  v->sel == 1 ? &mu_ct_white : &mu_ct_soft);
        mu_ct_say(MU_CX_ROW, rx + 15.0f, b[1] + 123.0f, "OK", v->sel == 2 ? &mu_ct_white : &mu_ct_soft);
        if (mu_ct_s.runs == 2) {
            mu_ct_say(MU_CX_FOOT, b[0] + MU_CT_W * 0.5f, b[3] - 11.0f, "onnxruntime.dll is missing", &mu_ct_red);
        } else if (to >= 0 && m->want == 0) {
            mu_ct_say(MU_CX_FOOT, b[0] + MU_CT_W * 0.5f, b[3] - 11.0f, mu_ct_no_ai(gm_80160980((u8) to), buf, sizeof buf),
                      mu_ct_s.server == 0 && mu_ct_s.refresh > 0 ? &mu_ct_gold : &mu_ct_red);
        } else if (to != kind) {
            snprintf(buf, sizeof buf, "Changes to %s", gm_80160980((u8) to));
            mu_ct_say(MU_CX_FOOT, b[0] + MU_CT_W * 0.5f, b[3] - 11.0f, buf, &mu_ct_gold);
        } else if (mu_ct_info(m->want, &a) && !a.here) {
            snprintf(buf, sizeof buf, a.download > 0 ? "Downloading %d MB" : "Downloads %d MB", a.mb);
            mu_ct_say(MU_CX_FOOT, b[0] + MU_CT_W * 0.5f, b[3] - 11.0f, buf, &mu_ct_gold);
        }
    } else {
        const int S = MU_CT_ROWS - 1;
        const f32 X = MU_CT_CX(mu_ct_port) - MU_CT_W * 0.5f;
        const s32* l;
        int n;
        l = mu_ct_list_of(v->page, &n);
        n--;
        snprintf(buf, sizeof buf, v->page == MU_CT_MINE ? "%d downloaded" : "%d on the server",
                 v->page == MU_CT_MINE ? mu_ct_s.here : mu_ct_s.server);
        if (v->page != MU_CT_PRESETS) {
            mu_ct_say(MU_CX_COUNT, b[2] - 12.0f, b[1] + 12.0f, buf, &mu_ct_head);
        }
        for (i = 0; i <= S; i++) {
            const int at = i == S ? n : v->top + i;
            MuCtAi a;
            if (i == S || at < n) {
                const char* s = mu_ct_called(l[at], buf, sizeof buf);
                const int known = mu_ct_info(l[at], &a);
                mu_ct_say(MU_CX_ROW, X + 21.0f, b[1] + 40.0f + 25.0f * (f32) i + (i == S ? 1.5f : 0.0f), s,
                          l[at] == mu_ct_ai ? &mu_ct_gold : !known || a.here ? &mu_ct_white : &mu_ct_grey);
            }
        }
        if (v->sel <= n) {
            mu_ct_details(l[v->sel], mu_ct_port < 2 ? X + MU_CT_W + 6.0f : b[0] + 10.0f, b[1] + 24.0f, b[3]);
        }
    }
}

/* ---- Pages. */

static void mu_ct_lists(void)   /* the port's fighter first */
{
    const int kind = mu_ct_kind(mu_ct_port);
    mu_ct_pre_n = mu_phillip_menu(MU_CT_PRESETS_OP, kind, 0, mu_ct_pre);
    mu_ct_pre[mu_ct_pre_n++] = MU_CT_ONE;
    mu_ct_mine_n = mu_phillip_menu(MU_CT_LIST_OP, 0, kind, mu_ct_mine);
    mu_ct_mine[mu_ct_mine_n++] = MU_CT_GET_MORE;
}

static void mu_ct_who_like(void)   /* the players the AI knows; one it doesn't know is its default */
{
    int i;
    mu_ct_likes_n = mu_phillip_menu(MU_CT_LIKE, mu_ct_ai, mu_ct_kind(mu_ct_port), mu_ct_likes);
    for (i = 0; i < mu_ct_likes_n && strcmp(mu_ct_likes[i], mu_ct_like) != 0; i++) {
    }
    if (i == mu_ct_likes_n) {
        mu_ct_like[0] = 0;
    }
}

static void mu_ct_follow(void)
{
    const int S = MU_CT_ROWS - 1;
    int n, top = mu_ct_now.top;
    mu_ct_list_of(mu_ct_now.page, &n);
    n--;
    if (mu_ct_now.sel < n) {
        top = top < mu_ct_now.sel ? top : mu_ct_now.sel;
        top = top > mu_ct_now.sel - S + 1 ? top : mu_ct_now.sel - S + 1;
    }
    top = top < n - S ? top : n - S;
    mu_ct_now.top = (s16) (top > 0 ? top : 0);
}

static void mu_ct_turn(int page, int sel)
{
    mu_ct_box_now(mu_ct_from);
    mu_ct_now.page = (u8) page;
    mu_ct_now.sel = (s16) sel;
    mu_ct_now.top = 0;
    mu_ct_box(page, mu_ct_to);
    mu_ct_k = -5;
    mu_ct_turned = 1;
}

static void mu_ct_to_shop(void)
{
    mu_ct_shop_n = mu_phillip_menu(MU_CT_LIST_OP, 1, mu_ct_kind(mu_ct_port), mu_ct_shop);
    mu_ct_shop[mu_ct_shop_n++] = MU_CT_AGAIN;
    mu_ct_turn(MU_CT_SHOP, 0);
}

static void mu_ct_to_list(int page, int at)   /* the presets, or the AIs here; at: the row the ring starts on */
{
    const s32* l;
    int i, n;
    mu_ct_lists();
    mu_ct_turn(page, 0);
    l = mu_ct_list_of(page, &n);
    for (i = 0; i < n; i++) {
        if (l[i] == at) {
            mu_ct_now.sel = (s16) i;
            if (i == n - 1 && n > MU_CT_ROWS) {
                mu_ct_now.top = (s16) (n - MU_CT_ROWS);
            }
        }
    }
    mu_ct_follow();
}

/* No list from the server yet: Auto can't say what it wants. */
static void mu_ct_need_list(int again)
{
    if (mu_ct_s.server == 0 && mu_ct_s.refresh <= 0 && (again || !mu_ct_list_asked)) {
        mu_ct_list_asked = 1;
        mu_phillip_menu(MU_CT_REFRESH, 0, 0, NULL);
    }
}

static void mu_ct_done(int his)
{
    MuCtPreset p;
    const int kind = mu_ct_kind(mu_ct_port), to = mu_ct_becomes(mu_ct_ai, kind);
    mu_phillip_menu(MU_CT_SET, mu_ct_port, his ? mu_ct_ai : 0, mu_ct_like);
    if (his && mu_ct_preset(mu_ct_ai, &p) && p.who >= 0) {
        mu_ct_fighter(mu_ct_port, p.who, p.costume);
    } else if (his && to != kind) {
        mu_ct_fighter(mu_ct_port, to, -1);
    }
    mu_ct_rest[mu_ct_port] = 60;   /* its AI at once */
    mu_ct_rest_key[mu_ct_port] = 0;
    mu_ct_asked[mu_ct_port] = 0;
    mu_ct_was_kind[mu_ct_port] = (u8) mu_ct_kind(mu_ct_port);
    sfxForward();
    mu_ct_closing = 1;
}

static void mu_ct_press(int pad, int door)
{
    int i;
    sfxForward();
    mu_ct_open = 1;
    mu_ct_closing = 0;
    mu_ct_t = 0;
    mu_ct_pad = (u8) (pad & 3);
    mu_ct_port = (u8) door;
    mu_ct_k = 15;
    mu_ct_turned = 0;
    mu_ct_ai = mu_ct_s.ai[door] != 0 ? mu_ct_s.ai[door] : MU_CT_BEST;
    snprintf(mu_ct_like, sizeof mu_ct_like, "%s", mu_ct_s.like[door]);
    mu_ct_now.page = MU_CT_TYPE;
    mu_ct_now.sel = mu_ct_s.ai[door] != 0;
    mu_ct_now.top = 0;
    mu_ct_box(MU_CT_TYPE, mu_ct_to);
    memcpy(mu_ct_from, mu_ct_to, sizeof mu_ct_from);
    mu_ct_hold = mu_ct_lit = mu_ct_hit[0] = mu_ct_hit[1] = 0;
    mu_ct_last = 0;
    mu_ct_lists();
    mu_ct_shop_n = 0;
    mu_ct_stepped = 0;
    for (i = 0; i < MU_CX_N; i++) {
        mu_ct_text[i] = mu_ct_text_new(mu_ct_kinds[i].sx, mu_ct_kinds[i].sy, mu_ct_kinds[i].w, mu_ct_kinds[i].align);
        mu_mode_over(mu_ct_text[i], 0x91);
    }
    mu_ct_dirty = 1;
}

/* A on a CPU's name tag, which vanilla leaves alone (its own box test for a player's). 1 when the window opened. */
static int mu_ct_try(struct CSSCursorData* cursor)
{
    int i;
    if (!mu_ct_on || !mu_ct_s.ready || mu_ct_open || mu_ct_carrier == NULL || mnCharSel_804D6CF6 != 0) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        HSD_JObj* j = NULL;
        Point3d v;
        if (mnCharSel_803F0DFC.doors[i].p_kind != 1 || (mu_ct_s.room[i] & 3) == 1) {
            continue;   /* (or a room's CPU that isn't this player's to change) */
        }
        lb_80011E24(mnCharSel_804D6CC0, &j, mnCharSel_803F0E8C[i].name_jointl, -1);
        if (j == NULL) {
            continue;
        }
        lb_8000B1CC(j, NULL, &v);
        if (cursor->xC > v.x - 4.7f && cursor->xC < v.x + 5.2f && cursor->x10 < v.y + 2.0f && cursor->x10 > v.y - 1.0f) {
            mu_ct_press(cursor->x4, i);
            return 1;
        }
    }
    return 0;
}

/* The slider of a CPU he plays is not there to hold. */
static int mu_ct_no_slider(int door)
{
    return mu_ct_his(door);
}

static void mu_ct_step_value(int dir)   /* Phillip's page, Left/Right */
{
    int i, n;
    if (mu_ct_now.sel == 0) {
        MuCtPreset p;
        if (!mu_ct_preset(mu_ct_ai, &p)) {   /* the one AI picked comes after the presets, while it is */
            mu_ct_stepped = mu_ct_ai;
        }
        n = mu_ct_pre_n - 1 + (mu_ct_stepped != 0);   /* not Pick one AI */
        for (i = 0; i < mu_ct_pre_n - 1 && mu_ct_pre[i] != mu_ct_ai; i++) {
        }
        i = (i + dir + n) % n;
        mu_ct_ai = i < mu_ct_pre_n - 1 ? mu_ct_pre[i] : mu_ct_stepped;
    } else if (mu_ct_own_name()) {
        return;
    } else {
        n = mu_ct_likes_n + 1;
        for (i = 0; i < mu_ct_likes_n && strcmp(mu_ct_likes[i], mu_ct_like) != 0; i++) {
        }
        i = i == mu_ct_likes_n ? 0 : i + 1;
        i = (i + dir + n) % n;
        snprintf(mu_ct_like, sizeof mu_ct_like, "%s", i == 0 ? "" : mu_ct_likes[i - 1]);
    }
    mu_ct_who_like();
}

static void mu_ct_input(void)
{
    const u32 trigger = HSD_PadCopyStatus[mu_ct_pad].trigger;
    const int ud = -mu_mode_dir(mu_ct_pad, HSD_PAD_DPADDOWN, HSD_PAD_DPADUP, 1);
    const int lr = ud != 0 ? 0 : mu_mode_dir(mu_ct_pad, HSD_PAD_DPADLEFT, HSD_PAD_DPADRIGHT, 0);
    const int dir = ud != 0 ? ud : lr * 2;
    MuCtView* v = &mu_ct_now;
    int fire, n;
    if (dir == 0 || dir != mu_ct_last) {
        mu_ct_hold = 0;
    }
    mu_ct_last = (s8) dir;
    fire = dir != 0 && (mu_ct_hold == 0 || (mu_ct_hold >= 14 && (mu_ct_hold - 14) % 4 == 0));
    if (dir != 0) {
        mu_ct_hold = mu_ct_hold < 200 ? mu_ct_hold + 1 : 197;
    }
    if (mu_ct_t < 12 || mu_ct_k < 9) {
        return;
    }
    if (v->page == MU_CT_TYPE) {
        if (trigger & (HSD_PAD_A | HSD_PAD_START)) {
            if (v->sel == 0) {
                mu_ct_done(0);
            } else {
                sfxForward();
                mu_ct_need_list(1);
                mu_ct_who_like();
                mu_ct_turn(MU_CT_PHILLIP, 2);
            }
        } else if (trigger & HSD_PAD_B) {
            sfxBack();
            mu_ct_closing = 1;
        } else if (fire && ud != 0) {
            v->sel ^= 1;
            sfxMove();
        }
    } else if (v->page == MU_CT_PHILLIP) {
        if ((trigger & HSD_PAD_START) || ((trigger & HSD_PAD_A) && v->sel == 2)) {
            mu_ct_done(1);
        } else if (trigger & HSD_PAD_A) {
            sfxForward();
            if (v->sel == 0) {
                mu_ct_to_list(MU_CT_PRESETS, mu_ct_ai);
            } else {
                v->sel = 2;
            }
        } else if (trigger & HSD_PAD_B) {
            sfxBack();
            mu_ct_turn(MU_CT_TYPE, 1);
        } else if (fire && ud != 0) {
            v->sel = (s16) ((v->sel + ud + 3) % 3);
            sfxMove();
        } else if (fire && lr != 0 && v->sel < 2) {
            mu_ct_hit[lr > 0] = 5;
            if (v->sel == 0 || !mu_ct_own_name()) {
                mu_ct_step_value(lr);
                sfxMove();
            }
        }
    } else {
        const s32* l = mu_ct_list_of(v->page, &n);
        const int at = v->sel < n ? l[v->sel] : 0;
        MuCtPreset p;
        MuCtAi a;
        if (trigger & HSD_PAD_A) {
            if (at == MU_CT_ONE) {
                sfxForward();
                mu_ct_to_list(MU_CT_MINE, mu_ct_ai);
            } else if (at == MU_CT_GET_MORE) {
                sfxForward();
                mu_ct_to_shop();
            } else if (at == MU_CT_AGAIN) {
                if (mu_ct_s.refresh > 0) {
                    lbAudioAx_80024030(3);
                } else {
                    sfxForward();
                    mu_phillip_menu(MU_CT_REFRESH, 0, 0, NULL);
                }
            } else if (mu_ct_preset(at, &p) || (mu_ct_info(at, &a) && a.here)) {
                sfxForward();
                mu_ct_ai = at;
                mu_ct_lists();
                mu_ct_who_like();
                mu_ct_turn(MU_CT_PHILLIP, 2);
            } else if (at > MU_CT_BEST && a.download <= 0) {
                sfxForward();
                mu_phillip_menu(MU_CT_DOWNLOAD, at, 0, NULL);
            } else {
                lbAudioAx_80024030(3);
            }
        } else if (trigger & HSD_PAD_B) {
            sfxBack();
            if (v->page == MU_CT_SHOP) {
                mu_ct_to_list(MU_CT_MINE, MU_CT_GET_MORE);
            } else if (v->page == MU_CT_MINE) {
                mu_ct_to_list(MU_CT_PRESETS, MU_CT_ONE);
            } else {
                mu_ct_turn(MU_CT_PHILLIP, 0);
            }
        } else if (fire && ud != 0) {
            v->sel = (s16) ((v->sel + ud + n) % n);
            mu_ct_follow();
            sfxMove();
        } else if (fire && lr != 0) {
            const int to = v->sel + lr * (MU_CT_ROWS - 1), was = v->sel;
            v->sel = (s16) (to < 0 ? 0 : to > n - 1 ? n - 1 : to);
            mu_ct_follow();
            if (v->sel != was) {
                sfxMove();
            }
        }
    }
}

/* Its texts went (a screen over the select): the window with them, never touched again. */
static void mu_iw_drop(void);
static void mu_ct_drop(void)
{
    int i;
    mu_iw_drop();
    mu_ct_carrier = NULL;
    for (i = 0; i < MU_CX_N; i++) {
        mu_ct_text[i] = NULL;
    }
    for (i = 0; i < 4; i++) {
        mu_ct_name[i] = NULL;
        mu_ct_panel[i] = mu_ct_knob[i] = NULL;
        mu_ct_word[i] = NULL;
        memset(mu_ct_bar[i], 0, sizeof mu_ct_bar[i]);
    }
    mu_ct_open = 0;
    mu_ct_t = 0;
}

static void mu_ct_close_now(void)
{
    int i;
    for (i = 0; i < MU_CX_N; i++) {
        mu_mode_free(&mu_ct_text[i]);
    }
    mu_ct_open = 0;
    mu_ct_t = 0;
}

/* The select's models and texts are there (at its start, and back from a screen over it). */
static void mu_ct_make(void)
{
    int i;
    mu_ct_drop();
    if (!mu_ct_on || !mu_lobby_text_ctx_set) {
        return;
    }
    mu_ct_s.serial = 0;
    mu_phillip_menu(MU_CT_STATE, 0, 0, &mu_ct_s);
    mu_ct_panels_find();
    mu_ct_carrier = HSD_SisLib_803A6754(0, mu_lobby_text_ctx);
    if (mu_ct_carrier != NULL && mu_ct_carrier->entity != NULL) {
        mu_ct_carrier->hidden = 1;
        mu_ct_carrier->entity->render_cb = mu_ct_draw;
        mu_mode_over(mu_ct_carrier, 0x90);
    }
    for (i = 0; i < 4; i++) {
        const int cpu = mnCharSel_803F0DFC.doors[i].p_kind == 1;
        mu_ct_name[i] = mu_ct_text_new(0.44f, 0.48f, 108.0f - mu_ps_cut / MU_CT_PX_X, 0);
        mu_ct_name_is[i][0] = 0;
        mu_ct_shut[i] = 0;
        mu_ct_shown[i] = (u8) mu_ct_his(i);
        mu_ct_was_cpu[i] = (u8) cpu;
        mu_ct_up[i] = 0;
        mu_ct_was_kind[i] = (u8) mu_ct_kind(i);
        mu_ct_rest[i] = 0;
        mu_ct_rest_key[i] = 0;
        mu_ct_asked[i] = 0;
    }
    mu_ct_list_asked = 0;
    mu_ct_warm = 8;
    mu_ct_known = 0;
}

/* The select starts: VS mode's own, for Melee (the replays he watches the match through are of nothing else), or a lobby
 * room's, where the room keeps the choice (MuCtState::room). */
static void mu_ct_enter(void)
{
    mu_ct_on = mu_phillip_menu_here() && !mu_slippi_css_online() && mnCharSel_804D6CF5 == 4 &&
               mnCharSel_804D6CB0->match_type == VS_MELEE && !mu_tmce_active();
    if (mu_ct_on) {
        if (!mu_lobby_on) {
            mu_mode_load_parts();   /* (a room's select has them: mu_mode_load) */
        }
        mu_ct_icons_load();
    }
    mu_ct_make();
}

/* The presets' own downloads. */
static void mu_ct_fetch(void)
{
    int i;
    if (mu_ct_open || !mu_ct_known || mu_lobby_on) {   /* (a room's: the PC that will run him gets it) */
        return;
    }
    for (i = 0; i < 4; i++) {
        const int kind = mu_ct_kind(i), foe = mu_ct_foe(i);
        const u32 key = (u32) (kind + 1) | (u32) (foe + 1) << 8 | 1u << 16;
        const MuCtMatch* m;
        MuCtPreset p;
        MuCtAi a;
        if (mnCharSel_803F0DFC.doors[i].p_kind != 1 || !mu_ct_his(i) || !mu_ct_preset(mu_ct_s.ai[i], &p)) {
            mu_ct_rest[i] = 0;
            continue;
        }
        mu_ct_need_list(0);
        if (key != mu_ct_rest_key[i]) {
            mu_ct_rest[i] = mu_ct_rest_key[i] == 0 ? mu_ct_rest[i] : 0;
            mu_ct_rest_key[i] = key;
        }
        if (mu_ct_rest[i] < 60) {
            mu_ct_rest[i]++;
            continue;
        }
        if (foe < 0 && p.kind != MU_CT_LEVEL) {   /* nobody to fight yet */
            continue;
        }
        m = mu_ct_match(i, mu_ct_s.ai[i], kind, foe);
        if (m->want != mu_ct_asked[i] && mu_ct_info(m->want, &a) && !a.here) {
            mu_ct_asked[i] = m->want;
            mu_phillip_menu(MU_CT_DOWNLOAD, m->want, 1, NULL);   /* before what an older choice still waits for */
        }
    }
}

static void mu_ct_frame(void)
{
    int i;
    if (!mu_ct_on) {
        return;
    }
    if (mu_phillip_menu(MU_CT_STATE, 0, 0, &mu_ct_s)) {
        mu_ct_dirty = 1;
        for (i = 0; i < 4; i++) {
            mu_ct_name_is[i][0] = 0;
        }
        if (mu_ct_open) {
            if (mu_ct_refreshing && mu_ct_s.refresh == 0 && mu_ct_shop_n > 0) {   /* new ones after the rows there are */
                static s32 fresh[MU_CT_LIST];
                const int n = mu_phillip_menu(MU_CT_LIST_OP, 1, mu_ct_kind(mu_ct_port), fresh);
                const int end = mu_ct_now.page == MU_CT_SHOP && mu_ct_now.sel == mu_ct_shop_n - 1;
                int k;
                mu_ct_shop_n--;
                for (i = 0; i < n && mu_ct_shop_n < MU_CT_LIST; i++) {
                    for (k = 0; k < mu_ct_shop_n && mu_ct_shop[k] != fresh[i]; k++) {
                    }
                    if (k == mu_ct_shop_n) {
                        mu_ct_shop[mu_ct_shop_n++] = fresh[i];
                    }
                }
                mu_ct_shop[mu_ct_shop_n++] = MU_CT_AGAIN;
                if (end) {
                    mu_ct_now.sel = (s16) (mu_ct_shop_n - 1);
                    mu_ct_follow();
                }
            }
            mu_ct_lists();
            if (mu_ct_now.page == MU_CT_MINE && mu_ct_now.sel >= mu_ct_mine_n) {
                mu_ct_now.sel = (s16) (mu_ct_mine_n - 1);
                mu_ct_follow();
            }
        }
        mu_ct_refreshing = mu_ct_s.refresh > 0;
    }
    if (!mu_ct_known && mu_ct_s.ready) {   /* the first select after the start is there before the list is */
        mu_ct_known = 1;
        for (i = 0; i < 4 && !mu_lobby_on; i++) {
            if (mnCharSel_803F0DFC.doors[i].p_kind == 1 && mu_ct_brings(i)) {
                mu_ct_was_kind[i] = (u8) mu_ct_kind(i);
            }
        }
    }
    /* His AI (or a pro) for one fighter, and the port given another: Auto, from here on. */
    for (i = 0; i < 4; i++) {
        const int kind = mu_ct_kind(i);
        MuCtAi a;
        MuCtPreset p;
        if (mnCharSel_803F0DFC.doors[i].p_kind != 1 || kind < 0 || mnCharSel_804A0BD0[i]->x5 != 0) {
            continue;
        }
        if ((u8) kind != mu_ct_was_kind[i]) {
            if (mu_ct_was_kind[i] < CKind_Playable_Count && (mu_ct_s.room[i] & 5) != 1 &&   /* a room's: by who chose */
                ((mu_ct_info(mu_ct_s.ai[i], &a) && !(a.mask >> kind & 1)) ||
                 (mu_ct_preset(mu_ct_s.ai[i], &p) && p.who >= 0 && p.who != kind)))
            {
                mu_phillip_menu(MU_CT_SET, i, MU_CT_BEST, mu_ct_s.like[i]);
            }
            mu_ct_was_kind[i] = (u8) kind;
        }
    }
    mu_ct_fetch();
    mu_ct_names();
    if (!mu_ct_open || mu_ct_carrier == NULL) {
        return;
    }
    if (mnCharSel_804D6CF6 != 0 ||
        (mu_lobby_on && (mnCharSel_803F0DFC.doors[mu_ct_port].p_kind != 1 || (mu_ct_s.room[mu_ct_port] & 3) == 1)))
    {   /* (the room can take the port away under it) */
        mu_ct_close_now();
        return;
    }
    mu_mode_clock++;
    mu_ct_lit = (u8) ((mu_ct_lit + 1) % 30);
    mu_ct_hit[0] -= mu_ct_hit[0] != 0;
    mu_ct_hit[1] -= mu_ct_hit[1] != 0;
    if (mu_ct_k < 15) {
        mu_ct_k++;
    }
    if (mu_ct_closing) {
        if (mu_ct_t == 0) {
            mu_ct_close_now();
            return;
        }
        mu_ct_t--;
    } else {
        if (mu_ct_t < 15) {
            mu_ct_t++;
        }
        mu_ct_input();
    }
    if (mu_ct_k >= 9 && memcmp(&mu_ct_view, &mu_ct_now, sizeof mu_ct_view) != 0) {
        mu_ct_view = mu_ct_now;
        mu_ct_dirty = 1;
    }
    if (mu_ct_dirty || mu_ct_hit[0] == 5 || mu_ct_hit[1] == 5) {
        if (mu_ct_k >= 9) {   /* an old page going keeps its words */
            mu_ct_dirty = 0;
            mu_ct_write();
        }
    }
    for (i = 0; i < MU_CX_N; i++) {
        const u8 v = (u8) (255.0f * mu_ct_alpha() + 0.5f);
        if (mu_ct_text[i] != NULL) {
            mu_ct_text[i]->text_color.a = v;
            mu_ct_text[i]->active_color.a = v;
            mu_ct_text[i]->hidden = v == 0;
        }
    }
}
