/* Ironman on a lobby room's select (docs/ironman-mode-2026-12-24.md; the agreed mockup: tools/melee_mockup/examples/
 * ironman/, whose numbers these are). Part of mn/mncharsel.c, which includes it after the CPU TYPE window.
 * Nobody picks a fighter: every player has a line of them in a random order, and after a match the winner's (or the
 * loser's) goes on to the next. The grid of fighters becomes the lines, a row a player, their coin on the fighter whose
 * turn it is. The room keeps the run (runtime/online/lobby_iron.cpp); this file shows it: mu_ir_row is what is on
 * screen, which follows the room's a step at a time, and stays from one select to the next so the step is seen on
 * coming back from the match. The win is the one every mode shares (mu_win_start). Places are the 640x480 picture's
 * pixels, y down. The room may have its players pick their lines first: mu_iron_pick.inc.
 * SPDX-License-Identifier: GPL-2.0-or-later */

#define MU_IR_W 62.0f            /* an icon, at the select's own size */
#define MU_IR_H 58.3f
#define MU_IR_X0 35.0f           /* the rows, from and to */
#define MU_IR_X1 607.0f
#define MU_IR_SLIDE 20           /* a row goes on by one, evenly: an unlocked fighter's icon's move */
#define MU_IR_TURN 10            /* a hidden fighter turns over */
#define MU_IR_FLASH 13           /* the icon's own flash, frames 10-22 */
#define MU_IR_NEXT 14            /* from the flash to the next fighter */
#define MU_IR_REST 24
#define MU_IR_FACE 24            /* a new line's fighter shows on the door */
#define MU_IR_READY 40           /* and the line can be played */
#define MU_IR_BACK 16            /* the select's first frames, before a step begins */
#define MU_IR_NOTE 170           /* the banner says who is out */
#define MU_IR_LETTERS_Y 36       /* a fighter's name on the icon: these rows of its 64x56 picture */
#define MU_IR_LETTERS_H 20

typedef struct MuIronShown {
    u8 on, out, quit, count, at;
    u8 known;                    /* this PC saw it picked: hidden lines hide nothing of it */
    u8 open;                     /* the fighters turned over (hidden ones); 0 at first */
    u8 turn;                     /* frames of turning the fighter whose turn it is */
    u8 flash;                    /* frames since it flashed; past MU_IR_FLASH none */
    u8 k;                        /* frames of the row's slide */
    s8 line[25];
    s8 face;                     /* the fighter on the door; -1 none yet */
    s16 age;                     /* frames since the line was dealt, below 0 waiting for the rows above */
    f32 off, was, to;            /* fighters gone out of sight on the left */
    f32 y, s, y0, s0, y1, s1;    /* the row's top and its icons' size; from, to */
} MuIronShown;

static MuIronShown mu_ir_row[4];
static u8 mu_ir_known;           /* mu_ir_row is of this game's room */
static u16 mu_ir_serial, mu_ir_end;
static u8 mu_ir_geo, mu_ir_geo_k;       /* the rows there are; frames since they changed */
static u8 mu_ir_step, mu_ir_step_t, mu_ir_step_end;   /* the ports going on by one */
static u8 mu_ir_over;            /* the run shown is over: 1 its last step, 2 the win */
static u8 mu_ir_win, mu_ir_lose;
static u16 mu_ir_t;              /* frames on this select */
static u8 mu_ir_pulse;
static u8 mu_ir_saved;           /* the grid is away: its icons' own state */
static u8 mu_ir_state[25];
static u32 mu_ir_flags[25];
static u8 mu_ir_loaded, mu_ir_warm;
static u8* mu_ir_letters;        /* the names' letters alone, an IA8 64x20 picture a fighter */
static u8* mu_ir_tile;           /* a hidden fighter's, RGBA8 64x56 */
static HSD_Text* mu_ir_carrier;
static HSD_Text* mu_ir_text;     /* "Forfeit" on the buttons */
static u8 mu_ir_text_is;
static u8 mu_ir_coin_seen;       /* the coins shown last frame: a new one doesn't glide in */

/* The game's own warning, Erase Data's (MnMaAll MenMainWarCmn, mndatadel.c). */
static HSD_Archive* mu_fw_ar;
static u8 mu_fw_kept;
static HSD_JObj* mu_fw_root;
static HSD_Text* mu_fw_text[2];
static u8 mu_fw_port, mu_fw_pad, mu_fw_yes, mu_fw_t;
static u8 mu_fw_answered;   /* it closed in this frame: the press that answered it is not the button's too */

static int mu_ir_wanted(void)
{
    return mu_lobby_on && mu_lobby_have && !mu_ps_on && mu_lobby.rule_special == MU_MODE_IRON;
}

/* ---- the pictures ---- */

static HSD_TObj* mu_ir_tex(int icon, int mesh)   /* the select's own icon: 0 its panel, 1 the fighter */
{
    HSD_JObj* j = NULL;
    HSD_DObj* d;
    lb_80011E24(mnCharSel_804D6CC0, &j, icons[icon].joint_id_vs, -1);
    d = j != NULL ? HSD_JObjGetDObj(j) : NULL;
    if (mesh == 1 && d != NULL) {
        d = d->next;
    }
    return d != NULL && d->mobj != NULL ? d->mobj->tobj : NULL;
}

static void mu_ir_lut(const u8* p, int fmt, u8* c)
{
    const u32 v = (u32) p[0] << 8 | p[1];
    if (fmt == GX_TL_RGB565) {
        c[0] = (u8) ((v >> 11) * 255 / 31);
        c[1] = (u8) ((v >> 5 & 63) * 255 / 63);
        c[2] = (u8) ((v & 31) * 255 / 31);
        c[3] = 255;
    } else if (fmt == GX_TL_IA8) {
        c[0] = c[1] = c[2] = p[1];
        c[3] = p[0];
    } else if (v & 0x8000) {
        c[0] = (u8) ((v >> 10 & 31) * 255 / 31);
        c[1] = (u8) ((v >> 5 & 31) * 255 / 31);
        c[2] = (u8) ((v & 31) * 255 / 31);
        c[3] = 255;
    } else {
        c[0] = (u8) ((v >> 8 & 15) * 17);
        c[1] = (u8) ((v >> 4 & 15) * 17);
        c[2] = (u8) ((v & 15) * 17);
        c[3] = (u8) ((v >> 12) * 255 / 7);
    }
}

/* A 64x56 C8 picture as RGBA bytes. */
static int mu_ir_read(const u8* img, int w, int h, int fmt, const u8* lut, int lut_fmt, int n, u8* out)
{
    int x, y;
    if (img == NULL || lut == NULL || w != 64 || h != 56 || fmt != GX_TF_C8) {
        return 0;
    }
    for (y = 0; y < 56; y++) {
        for (x = 0; x < 64; x++) {
            const int i = img[(y / 4 * 8 + x / 8) * 32 + (y & 3) * 8 + (x & 7)];
            mu_ir_lut(lut + 2 * (i < n ? i : 0), lut_fmt, out + 4 * (y * 64 + x));
        }
    }
    return 1;
}

static int mu_ir_read_icon(int icon, u8* out)
{
    const HSD_TObj* t = mu_ir_tex(icon, 1);
    const HSD_ImageDesc* im = t != NULL ? t->imagedesc : NULL;
    return im != NULL && t->tlut != NULL &&
           mu_ir_read(DP(im->image_ptr), im->width, im->height, (int) im->format, t->tlut->lut, (int) t->tlut->fmt,
                      t->tlut->n_entries, out);
}

/* The names' letters: what is not dark red in the name's strip and is not the frame every icon has. */
static int mu_ir_make_letters(u8* px)
{
    s32* sum = HSD_MemAlloc(56 * 64 * 3 * 2 * (ssize_t) sizeof(s32));
    int i, k, q, n = 0;
    if (sum == NULL) {
        return 0;
    }
    memset(sum, 0, 56 * 64 * 3 * 2 * sizeof(s32));
    for (i = 0; i < 25; i++) {
        if (!mu_ir_read_icon(i, px)) {
            continue;
        }
        n++;
        for (k = 0; k < 56 * 64; k++) {
            for (q = 0; q < 3; q++) {
                const s32 v = px[4 * k + q];
                sum[6 * k + q] += v;
                sum[6 * k + 3 + q] += v * v;
            }
        }
    }
    for (i = 0; i < 25 && n > 1; i++) {
        const int kind = icons[i].char_kind;
        const int top = kind == CKind_PopoNana || kind == CKind_Purin || kind == CKind_GameWatch ? 36 : 42;   /* two lines */
        u8* to = mu_ir_letters + i * (64 * MU_IR_LETTERS_H * 2);
        int x, y;
        memset(to, 0, 64 * MU_IR_LETTERS_H * 2);
        if (!mu_ir_read_icon(i, px)) {
            continue;
        }
        for (y = top; y < 53; y++) {
            for (x = 2; x < 62; x++) {
                const u8* p = px + 4 * (y * 64 + x);
                const s32* s = sum + 6 * (y * 64 + x);
                const int row = y - MU_IR_LETTERS_Y;
                int most = p[0] > p[1] ? p[0] : p[1], v;
                u8* t;
                most = p[2] > most ? p[2] : most;
                if (p[0] <= 45 || p[1] <= 45 || p[2] <= 45) {
                    continue;
                }
                if (y >= 50 || x < 4 || x >= 60) {
                    int same = 1, bright = 0;
                    for (q = 0; q < 3; q++) {
                        same &= n * s[3 + q] - s[q] * s[q] < 144 * n * n;
                        bright |= s[q] > 90 * n;
                    }
                    if (same && bright) {
                        continue;
                    }
                }
                v = most * 255 / 214;
                t = to + (row / 4 * 16 + x / 4) * 32 + ((row & 3) * 4 + (x & 3)) * 2;
                t[0] = 255;
                t[1] = (u8) (v > 255 ? 255 : v);
            }
        }
    }
    HSD_Free(sum);
    return n;
}

/* A hidden fighter: the stage select's tile for a stage not found yet, in the fighters' own frame. */
static int mu_ir_make_tile(u8* px)
{
    HSD_Archive* ar = NULL;
    const bool kept = lbArchive_80016F80(&ar, lbLang_IsSavedLanguageUS() ? "MnSlMap.usd" : "MnSlMap.dat");
    DISC_PTR(HSD_Joint)* models;
    const HSD_Joint* j;
    const HSD_DObjDesc* d;
    const HSD_MObjDesc* m;
    const HSD_TObjDesc* t;
    const HSD_ImageDesc* im;
    const HSD_TlutDesc* tl;
    int got = 0, x, y;
    u8* tile;
    if (ar == NULL) {
        return 0;
    }
    models = HSD_ArchiveGetPublicAddress(ar, "MnSelectStageDataTable");
    j = models != NULL ? DP(models[0x50 / 4]) : NULL;   /* icon_stacked's model, its first joint's second mesh */
    j = j != NULL ? DP(j->child) : NULL;
    d = j != NULL ? DP(j->u.dobjdesc) : NULL;
    d = d != NULL ? DP(d->next) : NULL;
    m = d != NULL ? DP(d->mobjdesc) : NULL;
    t = m != NULL ? DP(m->texdesc) : NULL;
    im = t != NULL ? DP(t->imagedesc) : NULL;
    tl = t != NULL ? DP(t->tlutdesc) : NULL;
    tile = HSD_MemAlloc(56 * 64 * 4);
    if (tile != NULL && im != NULL && tl != NULL &&
        mu_ir_read(DP(im->image_ptr), im->width, im->height, (int) im->format, DP(tl->lut), (int) tl->fmt, tl->n_entries, tile))
    {
        const int framed = mu_ir_read_icon(mu_lobby_icon_of(CKind_Mario), px);
        for (y = 0; y < 56; y++) {
            for (x = 0; x < 64; x++) {
                const int edge = y < 3 || y >= 53 || x < 3 || x >= 61;
                const u8* p = (edge && framed ? px : tile) + 4 * (y * 64 + x);
                u8* b = mu_ir_tile + (y / 4 * 16 + x / 4) * 64 + ((y & 3) * 4 + (x & 3)) * 2;
                b[0] = p[3];
                b[1] = p[0];
                b[32] = p[1];
                b[33] = p[2];
            }
        }
        got = 1;
    }
    if (tile != NULL) {
        HSD_Free(tile);
    }
    if (!kept) {
        lbArchive_80016EFC(ar);
    }
    return got;
}

static void mu_fw_make(void);

/* With the select, or as the room turns to Ironman: everything the rows and the warning need. */
static void mu_ir_load(void)
{
    u8* px;
    int names = 0, tile = 0;
    if (mu_ir_loaded) {
        return;
    }
    mu_ir_loaded = 1;
    px = HSD_MemAlloc(56 * 64 * 4);
    mu_ir_letters = HSD_MemAlloc(25 * 64 * MU_IR_LETTERS_H * 2);
    mu_ir_tile = HSD_MemAlloc(56 * 64 * 4);
    if (px != NULL && mu_ir_letters != NULL) {
        names = mu_ir_make_letters(px);
        DCStoreRange(mu_ir_letters, 25 * 64 * MU_IR_LETTERS_H * 2);
    }
    if (px != NULL && mu_ir_tile != NULL) {
        memset(mu_ir_tile, 0, 56 * 64 * 4);
        tile = mu_ir_make_tile(px);
        DCStoreRange(mu_ir_tile, 56 * 64 * 4);
    }
    if (px != NULL) {
        HSD_Free(px);
    }
    mu_fw_make();
    mu_sfx_words_load();
    mu_ir_warm = 8;
    OSReport("lobby: ironman: %d names, hidden tile %s, warning %s\n", names, tile ? "yes" : "no",
             mu_fw_root != NULL ? "yes" : "no");
}

static void mu_ir_free(void)   /* the select ends */
{
    if (mu_ir_letters != NULL) {
        HSD_Free(mu_ir_letters);
    }
    if (mu_ir_tile != NULL) {
        HSD_Free(mu_ir_tile);
    }
    if (mu_fw_ar != NULL && !mu_fw_kept) {
        lbArchive_80016EFC(mu_fw_ar);
    }
    mu_ir_letters = mu_ir_tile = NULL;
    mu_fw_ar = NULL;
    mu_fw_root = NULL;   /* (its object goes with the scene) */
    mu_fw_open = mu_ir_on = mu_ip_on = mu_ir_loaded = mu_ir_saved = mu_ir_warm = 0;
}

/* ---- the grid ---- */

static void mu_ir_grid(int away)
{
    int i;
    if (away == mu_ir_saved) {
        return;
    }
    mu_ir_saved = (u8) away;
    for (i = 0; i < 25; i++) {
        HSD_JObj* j = NULL;
        lb_80011E24(mnCharSel_804D6CC0, &j, icons[i].joint_id_vs, -1);
        if (away) {
            mu_ir_state[i] = icons[i].state;
            icons[i].state = 0;   /* nothing there to point at */
            if (j != NULL) {
                mu_ir_flags[i] = j->flags & JOBJ_HIDDEN;
                HSD_JObjSetFlags(j, JOBJ_HIDDEN);
            }
        } else {
            icons[i].state = mu_ir_state[i];
            if (j != NULL && !mu_ir_flags[i]) {
                HSD_JObjClearFlags(j, JOBJ_HIDDEN);
            }
        }
    }
}

/* ---- where the rows are ---- */

static f32 mu_ir_pitch(f32 s)
{
    return 63.7f * s + 0.8f * (1.0f - s);
}

static int mu_ir_seen(f32 s)
{
    return (int) ((MU_IR_X1 - MU_IR_X0 + 2.0f) / mu_ir_pitch(s) + 0.02f);
}

static f32 mu_ir_wants(const MuIronShown* r)   /* one or two of the fighters gone by stay in sight */
{
    const int n = mu_ir_seen(r->s1), last = r->count - n;
    int off = r->at - (n > 9 ? 2 : 1);
    off = off > last ? last : off;
    return off > 0 ? (f32) off : 0.0f;
}

static void mu_ir_place(void)
{
    static const f32 lay[5][2] = { { 66.0f, 1.0f }, { 66.0f, 1.0f }, { 66.0f, 1.0f }, { 61.5f, 1.0f }, { 46.4f, 0.747f } };
    int i, k = 0, n = 0, have = 0;
    f32 u;
    for (i = 0; i < 4; i++) {
        have |= mu_ir_row[i].on << i;
        n += mu_ir_row[i].on;
    }
    if (have != mu_ir_geo) {
        const f32 h = lay[n][0], s = lay[n][1], top = 70.0f + (184.0f - (f32) (n - 1) * h - MU_IR_H * s) * 0.5f;
        for (i = 0; i < 4; i++) {
            MuIronShown* r = &mu_ir_row[i];
            if (!r->on) {
                continue;
            }
            r->y1 = top + (f32) k++ * h;
            r->s1 = s;
            r->y0 = mu_ir_geo >> i & 1 ? r->y : r->y1;
            r->s0 = mu_ir_geo >> i & 1 ? r->s : s;
        }
        mu_ir_geo = (u8) have;
        mu_ir_geo_k = 0;
    } else if (mu_ir_geo_k < MU_IR_SLIDE) {
        mu_ir_geo_k++;
    }
    u = (f32) mu_ir_geo_k / (f32) MU_IR_SLIDE;
    for (i = 0; i < 4; i++) {
        MuIronShown* r = &mu_ir_row[i];
        r->y = r->y0 + (r->y1 - r->y0) * u;
        r->s = r->s0 + (r->s1 - r->s0) * u;
    }
}

/* ---- the run ---- */

static const char* mu_ir_name(int i, char* buf, int size)
{
    const MuLobbyPortInfo* p = &mu_lobby.port[i];
    if (p->kind == 2 || p->name[0] == 0) {
        snprintf(buf, (__SIZE_TYPE__) size, p->kind == 2 ? "CPU %d" : "Player %d", i + 1);
    } else {
        snprintf(buf, (__SIZE_TYPE__) size, "%s", p->name);
    }
    return buf;
}

static int mu_ir_left(int but)   /* the players still in it; how many, port `but` apart */
{
    int i, n = 0;
    for (i = 0; i < 4; i++) {
        n += i != but && mu_ir_row[i].on && !mu_ir_row[i].out;
    }
    return n;
}

static void mu_ir_tell(int i, int quit)
{
    char name[32];
    const int n = mu_ir_left(-1);
    if (n < 2) {
        return;
    }
    snprintf(mu_ir_note, sizeof mu_ir_note, "%s %s: %d left", mu_ir_name(i, name, sizeof name), quit ? "forfeited" : "is out", n);
    mu_ir_note_t = 0;
}

static void mu_ir_show(int i, int quiet)   /* the fighter whose turn it is goes on the door */
{
    MuIronShown* r = &mu_ir_row[i];
    r->face = r->at < r->count ? r->line[r->at] : -1;
    if (!quiet && r->face >= 0) {
        const int icon = mu_lobby_icon_of(r->face);
        lbAudioAx_800237A8(0xB8, 0x7F, 0x40);
        if (icon < CSS_NONE) {
            lbAudioAx_80023870(icons[icon].sfx, 0x7F, 0x40, icon + 0x8A);
        }
    }
}

static int mu_ir_same_line(const MuIronShown* r, const MuIronLine* l)
{
    int k;
    if (r->count != l->count) {
        return 0;
    }
    for (k = 0; k < r->count && k < 25; k++) {
        if (r->line[k] >= 0 && l->line[k] >= 0 && r->line[k] != l->line[k]) {
            return 0;
        }
    }
    return 1;
}

/* The room's line as it is, nothing moving; dealt: its icons open one after another instead. */
static void mu_ir_take(int i, const MuIronLine* l, int dealt, int age)
{
    MuIronShown* r = &mu_ir_row[i];
    const f32 y = r->y, s = r->s, y0 = r->y0, s0 = r->s0, y1 = r->y1, s1 = r->s1;
    memset(r, 0, sizeof *r);
    r->y = y; r->s = s; r->y0 = y0; r->s0 = s0; r->y1 = y1; r->s1 = s1;
    r->on = 1;
    r->out = l->out;
    r->quit = l->quit;
    r->count = l->count > 25 ? 25 : l->count;
    r->at = l->at > r->count ? r->count : l->at;
    memcpy(r->line, l->line, sizeof r->line);
    r->known = mu_lobby.iron_known >> i & 1;
    r->flash = 99;
    r->to = -1.0f;   /* (set at once) */
    r->face = -1;
    r->age = (s16) (dealt ? age : 1000);
    r->open = r->at;
    if (!dealt) {
        r->open = (u8) (r->at + 1);
        r->face = r->at < r->count ? r->line[r->at] : r->count > 0 ? r->line[r->count - 1] : -1;
    }
}

static void mu_ir_deal(void)
{
    int i;
    mu_ir_step = mu_ir_over = 0;
    mu_ir_serial = mu_lobby.iron_serial;
    mu_ir_geo = 0;
    for (i = 0; i < 4; i++) {
        mu_ir_row[i].on = 0;
        if (i < mu_lobby.ports && mu_lobby.iron[i].on) {
            mu_ir_take(i, &mu_lobby.iron[i], 1, -8 * i);
        }
    }
}

static void mu_ir_win_now(void)
{
    mu_ir_over = 2;
    mu_win_start(mu_ir_win, mu_ir_lose);
}

/* What the room has that is not shown yet: begins the next step. */
static void mu_ir_sync(void)
{
    int i, step = 0, had = 0, any = 0;
    if (mu_ir_step || mu_ir_t < MU_IR_BACK) {
        return;
    }
    for (i = 0; i < 4; i++) {
        any |= mu_ir_row[i].on;
        had |= mu_ir_row[i].on && i < mu_lobby.ports && mu_lobby.iron[i].on && !mu_ir_same_line(&mu_ir_row[i], &mu_lobby.iron[i]);
    }
    if (mu_ir_over == 2) {
        if (mu_sfx_t == 0 && !mu_lobby.iron_picking) {
            mu_ir_deal();
        } else if (mu_sfx_t == 0) {
            mu_ir_over = 0;   /* new lines are picked first (mu_ir_frame) */
        }
        return;
    }
    if (mu_lobby.iron_end_serial != mu_ir_end) {
        const int ours = mu_ir_known && any && mu_lobby.iron_end_serial != 0 && mu_lobby.iron_end_run == mu_ir_serial;
        mu_ir_end = mu_lobby.iron_end_serial;
        if (ours) {
            mu_ir_over = 1;
            mu_ir_win = mu_lobby.iron_win;
            mu_ir_lose = mu_lobby.iron_lose;
            for (i = 0; i < 4; i++) {
                MuIronShown* r = &mu_ir_row[i];
                if (!r->on || r->out) {
                    continue;
                }
                if (mu_lobby.iron_end_how == 2) {
                    /* given up: the last one to (a side's CPUs lose with them, still in it) */
                    if ((mu_ir_lose >> i & 1) && i < mu_lobby.ports && mu_lobby.port[i].kind != 2) {
                        r->out = r->quit = 1;
                        r->turn = 0;
                    }
                } else if (r->at + 1 == r->count && ((mu_lobby.iron_end_how == 0 ? mu_ir_win : mu_ir_lose) >> i & 1)) {
                    step |= 1 << i;
                }
            }
            if (step == 0) {
                mu_ir_win_now();
                return;
            }
        }
    }
    if (mu_ir_over == 0) {
        if (!mu_ir_known || mu_lobby.iron_serial != mu_ir_serial || (had && !any)) {
            mu_ir_known = 1;
            mu_ir_deal();
            return;
        }
        for (i = 0; i < 4; i++) {
            MuIronShown* r = &mu_ir_row[i];
            const MuIronLine* l = &mu_lobby.iron[i];
            int k;
            if (i >= mu_lobby.ports || !l->on) {
                r->on = 0;
                continue;
            }
            if (!r->on || !mu_ir_same_line(r, l)) {
                /* somebody else's, or the player came from another port with it */
                int from = -1;
                for (k = 0; k < 4; k++) {
                    if (k != i && mu_ir_row[k].on && mu_ir_same_line(&mu_ir_row[k], l) && mu_ir_row[k].line[0] == l->line[0]) {
                        from = k;
                    }
                }
                mu_ir_take(i, l, from < 0, -20);
                continue;
            }
            r->known = mu_lobby.iron_known >> i & 1;
            for (k = 0; k < 25; k++) {
                if (l->line[k] >= 0) {
                    r->line[k] = l->line[k];
                }
            }
            if (l->at == r->at + 1 && !r->out) {
                step |= 1 << i;   /* (out with it, if it was their last) */
            } else if (l->at != r->at) {
                mu_ir_take(i, l, 0, 0);
            } else if (l->out && !r->out) {
                r->out = 1;
                r->quit = l->quit;
                r->turn = 0;
                mu_ir_tell(i, l->quit);
            }
        }
    }
    if (step != 0) {
        mu_ir_step = (u8) step;
        mu_ir_step_t = 0;
        mu_ir_step_end = 0;
    }
}

/* The ports whose line goes on: a flash, the row slides, the next fighter comes on the door. */
static void mu_ir_steps(void)
{
    int i, t;
    if (!mu_ir_step) {
        return;
    }
    t = mu_ir_step_t++;
    if (t == 0) {
        lbAudioAx_80024030(2);
    }
    for (i = 0; i < 4; i++) {
        MuIronShown* r = &mu_ir_row[i];
        if (!(mu_ir_step >> i & 1)) {
            continue;
        }
        if (!r->on) {
            mu_ir_step &= (u8) ~(1 << i);
            continue;
        }
        if (t == 0) {
            r->flash = 0;
        }
        if (t == MU_IR_NEXT) {
            r->at++;
            if (r->at >= r->count) {
                mu_ir_step &= (u8) ~(1 << i);
                if (mu_ir_over ? mu_lobby.iron_end_how == 1 : mu_lobby.iron_loser) {
                    r->out = 1;
                    if (!mu_ir_over) {
                        mu_ir_tell(i, 0);
                        lbAudioAx_80024030(0);
                    }
                }
            } else {
                const int wait = MU_IR_NEXT + (mu_ir_wants(r) != r->to ? MU_IR_SLIDE : 4);
                mu_ir_step_end = (u8) (wait > mu_ir_step_end ? wait : mu_ir_step_end);
            }
        }
        if (mu_ir_step_end != 0 && t == mu_ir_step_end) {
            if (mu_lobby.iron_hidden && !r->known) {
                r->turn = 1;
            } else {
                mu_ir_show(i, 0);
                r->flash = 0;
            }
        }
    }
    if (mu_ir_step_end != 0 && t > mu_ir_step_end + MU_IR_REST) {
        mu_ir_step = 0;
    }
    if (mu_ir_step == 0 && mu_ir_over == 1) {
        mu_ir_win_now();
    }
}

static void mu_ir_rows(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        MuIronShown* r = &mu_ir_row[i];
        f32 to;
        if (!r->on) {
            continue;
        }
        if (r->age < 1000) {
            r->age++;
        }
        if (r->flash < 99) {
            r->flash++;
        }
        if (r->age == MU_IR_FACE && r->face < 0) {
            if (mu_lobby.iron_hidden && !r->known) {
                r->turn = 1;
            } else {
                mu_ir_show(i, 1);
                r->flash = 0;
            }
        }
        if (r->turn != 0) {
            if (r->turn == 6) {
                r->open = (u8) (r->at + 1);
                mu_ir_show(i, !mu_ir_step);
            }
            if (++r->turn > MU_IR_TURN) {
                r->turn = 0;
                r->flash = 0;
            }
        }
        to = mu_ir_wants(r);
        if (to != r->to) {
            r->was = r->off;
            r->k = r->to < 0.0f || !mu_ir_step ? MU_IR_SLIDE : 0;
            r->to = to;
        }
        if (r->k < MU_IR_SLIDE) {
            r->k++;
        }
        r->off = r->was + (r->to - r->was) * (f32) r->k / (f32) MU_IR_SLIDE;
    }
}

static int mu_ir_rests(void)   /* nothing moves: the run can be played */
{
    int i;
    for (i = 0; i < 4; i++) {
        if (mu_ir_row[i].on && (mu_ir_row[i].age <= MU_IR_READY || mu_ir_row[i].turn != 0)) {
            return 0;
        }
    }
    return !mu_ip_on && mu_ir_step == 0 && mu_ir_over == 0 && mu_ir_serial == mu_lobby.iron_serial && mu_ir_end == mu_lobby.iron_end_serial;
}

static int mu_ir_can_ready(int p)
{
    return !mu_ir_on || (mu_ir_rests() && !mu_fw_open && mu_ir_row[p].on && !mu_ir_row[p].out);
}

/* The door's box: 18 OUT, 19 OUT and Forfeit, 20 NEXT RUN (mu_lobby_win_text). */
static int mu_ir_box(int i)
{
    const MuIronShown* r;
    if (!mu_ir_on || i > 3 || i >= mu_lobby.ports || mu_ir_over == 2) {
        return 0;
    }
    r = &mu_ir_row[i];
    if (r->on) {
        return !r->out ? 0 : r->quit ? 19 : 18;
    }
    return mu_lobby.port[i].kind >= 1 && mu_lobby.port[i].kind <= 3 && mu_lobby.iron_started && !mu_lobby.iron[i].on ? 20 : 0;
}

/* The fighter the door shows: the line's, not the room's, which is a step ahead while the row moves. */
static void mu_ir_door(int i, MuLobbyDoor* d)
{
    const int c = mu_ip_on ? mu_ip_face(i) : mu_ir_row[i].on ? mu_ir_row[i].face : -1;
    if (d->kind != 0 && d->kind != 1) {
        return;
    }
    d->costume = c >= 0 && c == mu_lobby.port[i].character ? mu_lobby.port[i].costume : 0;
    d->character = c;
}

/* ---- the coins: on the fighter whose turn it is, on the last one of a line played through ---- */

static int mu_ir_hides_coin(int i)
{
    const MuIronShown* r = &mu_ir_row[i & 3];
    if (mu_ip_on) {   /* only in the hands here */
        return mu_mode_open || !mu_ip_mine(i) || mnCharSel_804A0BD0[i]->x5 == 0;
    }
    if (mu_mode_open || i > 3 || !r->on || r->out || r->age <= MU_IR_FACE) {
        mu_ir_coin_seen &= (u8) ~(1 << i);
        return 1;
    }
    return 0;
}

static void mu_ir_coin(struct CSSCharModel* coin, HSD_JObj* jobj)
{
    const MuIronShown* r = &mu_ir_row[coin->x4];
    const f32 at = (f32) (r->at < r->count ? r->at : r->count - 1);
    const f32 x = MU_IR_X0 + (at - r->off) * mu_ir_pitch(r->s) + MU_IR_W * r->s * 0.5f;
    const f32 y = r->y + (MU_IR_H * 0.5f - 6.0f) * r->s;
    coin->x8 = (x - 320.0f) * MU_CT_PX_X;
    coin->xC = (240.0f - y) * MU_MODE_PX;
    if (!(mu_ir_coin_seen >> coin->x4 & 1)) {
        coin->x10 = coin->x8;
        coin->x14 = coin->xC;
        mu_ir_coin_seen |= (u8) (1 << coin->x4);
    }
    HSD_JObjSetScaleX(jobj, r->s);
    HSD_JObjSetScaleY(jobj, r->s);
    HSD_JObjSetScaleZ(jobj, r->s);
}

static void mu_ir_coins_back(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        HSD_JObj* j = mnCharSel_804A0BD0[i] != NULL ? GET_JOBJ(mnCharSel_804A0BD0[i]->gobj) : NULL;
        if (j != NULL) {
            HSD_JObjSetScaleX(j, 1.0f);
            HSD_JObjSetScaleY(j, 1.0f);
            HSD_JObjSetScaleZ(j, 1.0f);
        }
    }
}

/* ---- drawing ---- */

static void mu_ir_color(int i, f32* c)   /* 0-255: the player's own, else the port's; a CPU's grey; a team's in Team Battle */
{
    static const f32 port[4][3] = { { 255, 64, 64 }, { 84, 118, 255 }, { 255, 204, 36 }, { 60, 220, 80 } };
    static const u8 team[4] = { 0, 1, 3, 2 };
    const int kind = mu_lobby.port[i].kind;
    u8 r, g, b;
    if (mu_lobby.teams) {
        memcpy(c, port[team[mu_lobby.port[i].team & 3]], sizeof port[0]);
    } else if (kind == 2) {
        c[0] = c[1] = 190.0f;
        c[2] = 198.0f;
    } else if (mu_player_color(i, &r, &g, &b)) {
        c[0] = r;
        c[1] = g;
        c[2] = b;
    } else {
        memcpy(c, port[i], sizeof port[0]);
    }
}

/* A picture from x0 to x1, cut where the rows end. */
static void mu_ir_quad(f32 x0, f32 y0, f32 x1, f32 y1)
{
    const f32 l = MU_IR_X0 - 1.0f, r = MU_IR_X1 + 2.0f;
    const f32 a = x0 < l ? l : x0, b = x1 > r ? r : x1;
    if (a < b) {
        mu_mode_quad(a, y0, b, y1, (a - x0) / (x1 - x0), 0.0f, (b - x0) / (x1 - x0), 1.0f);
    }
}

static int mu_ir_bind(const HSD_TObj* t)
{
    const HSD_ImageDesc* im = t != NULL ? t->imagedesc : NULL;
    GXTexObj tex;
    if (im == NULL || DP(im->image_ptr) == NULL) {
        return 0;
    }
    if (t->tlut != NULL && t->tlut->lut != NULL) {
        GXTlutObj tl;
        GXInitTlutObj(&tl, t->tlut->lut, t->tlut->fmt, t->tlut->n_entries);
        GXLoadTlut(&tl, GX_TLUT0);
        GXInitTexObjCI(&tex, DP(im->image_ptr), im->width, im->height, (GXTexFmt) im->format, GX_CLAMP, GX_CLAMP, GX_FALSE,
                       GX_TLUT0);
    } else {
        GXInitTexObj(&tex, DP(im->image_ptr), im->width, im->height, (GXTexFmt) im->format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    }
    GXLoadTexObj(&tex, GX_TEXMAP0);
    return 1;
}

static void mu_ir_bind_made(u8* img, int h, GXTexFmt fmt)
{
    GXTexObj tex;
    GXInitTexObj(&tex, img, 64, (u16) h, fmt, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXLoadTexObj(&tex, GX_TEXMAP0);
}

static u8 mu_ir_u8(f32 v)
{
    return (u8) (v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v + 0.5f);
}

/* The icon's panel: its picture between its two colours, as the select's material has it. */
static void mu_ir_look_panel(const f32* dark, const f32* light, f32 lit, f32 a)
{
    GXColor c;
    c.r = mu_ir_u8(dark[0] * lit); c.g = mu_ir_u8(dark[1] * lit); c.b = mu_ir_u8(dark[2] * lit); c.a = mu_ir_u8(255.0f * a);
    GXSetTevColor(GX_TEVREG0, c);
    c.r = mu_ir_u8(light[0] * lit); c.g = mu_ir_u8(light[1] * lit); c.b = mu_ir_u8(light[2] * lit);
    GXSetTevColor(GX_TEVREG1, c);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C0, GX_CC_C1, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
}

/* The name again in the player's colour: twice the colour's half, as its letters are at most 204 of 255. */
static void mu_ir_look_name(const f32* ink, f32 lit, f32 a)
{
    GXColor c;
    c.r = mu_ir_u8(ink[0] * lit * 0.625f); c.g = mu_ir_u8(ink[1] * lit * 0.625f); c.b = mu_ir_u8(ink[2] * lit * 0.625f);
    c.a = mu_ir_u8(255.0f * a);
    GXSetTevColor(GX_TEVREG0, c);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
}

static void mu_ir_scale2(int on)
{
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, on ? GX_CS_SCALE_2 : GX_CS_SCALE_1, on ? GX_TRUE : GX_FALSE, GX_TEVPREV);
}

/* The panel's dark colour through the icon's own flash (frames 10-22 of its animation). */
static void mu_ir_dark(int f, f32* c)
{
    static const f32 rest[3] = { 0.0f, 25.5f, 51.0f };
    const f32 u = f >= 12 ? 0.0f : (f32) (f % 6 < 3 ? f % 6 : 6 - f % 6) / 3.0f;
    int q;
    for (q = 0; q < 3; q++) {
        c[q] = rest[q] + (153.0f - rest[q]) * u;
    }
}

/* One of the rows' three layers: 0 the panels, 1 the fighters, 2 their names. A layer at a time, so little is set anew. */
static void mu_ir_layer(int i, int layer, const f32* ink)
{
    static const f32 pale[3] = { 204.0f, 204.0f, 229.0f };
    const MuIronShown* r = &mu_ir_row[i];
    const f32 pitch = mu_ir_pitch(r->s), w = MU_IR_W * r->s, h = MU_IR_H * r->s;
    const int first = (int) (r->off + 0.99f);
    int k, looks = -1;
    for (k = 0; k < r->count; k++) {
        const f32 x = MU_IR_X0 + ((f32) k - r->off) * pitch;
        const int born = r->age - (k > first ? k - first : 0) - 1;
        const int here = k == r->at, now = here && !r->out, gone = k < r->at || r->out;
        const int turning = now && r->turn != 0, flash = here && r->flash < MU_IR_FLASH;
        const int hidden = mu_lobby.iron_hidden && !r->known && k >= r->open;
        const int icon = r->line[k] >= 0 ? mu_lobby_icon_of(r->line[k]) : CSS_NONE;
        const f32 lit = gone ? 0.32f : 1.0f;
        f32 wide, mid;
        if (x < MU_IR_X0 - pitch || x > MU_IR_X1 || born <= 0 || (icon >= CSS_NONE && !hidden)) {
            continue;
        }
        wide = turning ? cosf(3.1415927f * (f32) r->turn / (f32) MU_IR_TURN) : born < 5 ? (f32) born / 5.0f : 1.0f;
        wide = wide < 0.0f ? -wide : wide;
        wide = (wide < 0.02f ? 0.02f : wide) * w;
        mid = x + w * 0.5f;
        if (layer == 0) {
            const int look = now * 4 + gone * 2 + flash;
            if (!mu_ir_bind(mu_ir_tex(icon < CSS_NONE ? icon : 1, 0))) {
                continue;
            }
            if (look != looks || flash) {
                f32 dark[3];
                mu_ir_dark(flash ? r->flash : MU_IR_FLASH, dark);
                mu_ir_look_panel(dark, now ? ink : pale, lit, 1.0f);
                looks = look;
            }
            mu_ir_quad(mid - wide * 0.4801f, r->y + h * 0.01992f, mid + wide * 0.4801f, r->y + h * 0.98f);
            continue;
        }
        if (layer == 2 && (hidden || mu_ir_letters == NULL)) {
            continue;
        }
        if (layer == 1 && !hidden) {
            if (!mu_ir_bind(mu_ir_tex(icon, 1))) {
                continue;
            }
        } else if (layer == 1) {
            if (mu_ir_tile == NULL) {
                continue;
            }
            mu_ir_bind_made(mu_ir_tile, 56, GX_TF_RGBA8);
        } else {
            mu_ir_bind_made(mu_ir_letters + icon * (64 * MU_IR_LETTERS_H * 2), MU_IR_LETTERS_H, GX_TF_IA8);
        }
        if (looks != gone) {
            if (layer == 1) {
                mu_mode_look(MU_ML_BOTH, lit, lit, lit, 1.0f);
            } else {
                mu_ir_look_name(ink, lit, 1.0f);
            }
            looks = gone;
        }
        if (layer == 1) {
            mu_ir_quad(mid - wide * 0.5f, r->y, mid + wide * 0.5f, r->y + h);
        } else {
            mu_ir_quad(mid - wide * 0.5f, r->y + h * (MU_IR_LETTERS_Y / 56.0f), mid + wide * 0.5f,
                       r->y + h * ((MU_IR_LETTERS_Y + MU_IR_LETTERS_H) / 56.0f));
        }
    }
}

/* Tournament's box round the fighter whose turn it is, in the player's colour. */
static void mu_ir_round(int i, const f32* ink)
{
    static const f32 us[4] = { 0.0f, 1.0f, 1.0f, 0.0f }, vs[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const MuIronShown* r = &mu_ir_row[i];
    const f32 x = MU_IR_X0 + ((f32) r->at - r->off) * mu_ir_pitch(r->s), n = 14.0f * r->s + 3.0f, c = n < 12.0f ? n : 12.0f;
    const f32 l = x - 2.5f, t = r->y - 2.5f, e = x + MU_IR_W * r->s + 2.5f, b = r->y + MU_IR_H * r->s + 2.0f;
    const f32 xs[4] = { l, l + c, e - c, e }, ys[4] = { t, t + c, b - c, b };
    const int f = mu_ir_pulse % 11;
    const f32 k = (1.15f - 0.4f * (f <= 5 ? (f32) f / 5.0f : 1.0f)) / 255.0f;
    int h, v, q;
    f32 col[3];
    if (r->out || r->at >= r->count || r->age <= MU_IR_FACE || !mu_mode_use(MU_MP_PICK)) {
        return;
    }
    for (q = 0; q < 3; q++) {
        col[q] = ink[q] * k > 1.0f ? 1.0f : ink[q] * k;
    }
    mu_mode_look(MU_ML_BOTH, col[0], col[1], col[2], 1.0f);
    for (v = 0; v < 3; v++) {
        for (h = 0; h < 3; h++) {
            mu_mode_quad(xs[h], ys[v], xs[h + 1], ys[v + 1], us[h], vs[v], us[h + 1], vs[v + 1]);
        }
    }
}

#include "mu_iron_pick.inc"

/* ---- giving up: a button over the name tag of each player of this PC, and the game's warning ---- */

static int mu_fw_offered(int i)
{
    return mu_ir_on && i < 4 && i < mu_lobby.ports && (mu_lobby.iron_forfeit >> i & 1) && mu_lobby.phase == 0 &&
           mu_lobby.port[i].kind == 1 && !mu_rp_moves(i) && mu_ir_rests() && mu_ir_row[i].on && !mu_ir_row[i].out &&
           mu_ir_left(-1) > 1 && mnCharSel_803F0E8C[i].data != NULL && mnCharSel_803F0E8C[i].data->state == 0 &&
           mu_lobby.profile_port != i;
}

static int mu_fw_over(const struct CSSCursorData* c, int i)   /* the hand's finger is on the button */
{
    HSD_JObj* j = NULL;
    Point3d v;
    if (c == NULL || c->x5 == 1 || c->x5 == 3) {
        return 0;
    }
    lb_80011E24(mnCharSel_804D6CC0, &j, mnCharSel_803F0E8C[i].name_jointl, -1);
    if (j == NULL) {
        return 0;
    }
    lb_8000B1CC(j, NULL, &v);
    return c->xC > v.x - 4.7f && c->xC < v.x + 5.2f && c->x10 >= v.y + 2.4f && c->x10 < v.y + 5.2f;
}

static int mu_fw_lit(int i)
{
    return mu_fw_offered(i) && !mu_fw_open && !mu_mode_open && mu_fw_over(mnCharSel_804A0BC0[i], i);
}

static void mu_fw_buttons(void)
{
    const u16 was = mu_mode_clock;
    int i;
    mu_mode_clock = mu_ir_pulse;
    for (i = 0; i < 4; i++) {
        const f32 x = MU_CT_CX(i);
        if (!mu_fw_offered(i) || !mu_mode_use(MU_MP_PLATE)) {
            continue;
        }
        mu_mode_look(MU_ML_FLAT, 0.04f, 0.04f, 0.06f, 0.8f);
        mu_mode_quad(x - 41.0f, 363.0f, x + 44.0f, 381.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        mu_mode_row(x - 47.0f, 372.0f, 96.0f, 0.66f, mu_fw_lit(i), 0.0f, 0.0f, 1.0f);
    }
    mu_mode_clock = was;
}

static void mu_fw_words(void)   /* the buttons' word, again when one comes, goes or is pointed at */
{
    int i, is = 0;
    for (i = 0; i < 4; i++) {
        is |= mu_fw_offered(i) << i | mu_fw_lit(i) << (4 + i);
    }
    if (is == mu_ir_text_is || mu_ir_carrier == NULL) {
        return;
    }
    mu_ir_text_is = (u8) is;
    mu_mode_free(&mu_ir_text);
    if (is == 0) {
        return;
    }
    mu_ir_text = mu_ct_text_new(0.46f, 0.5f, 62.0f, 1);
    for (i = 0; i < 4; i++) {
        if (is >> i & 1) {
            mu_ct_put(mu_ir_text, MU_CT_CX(i) - 3.0f, 372.0f, "Forfeit", is >> (4 + i) & 1 ? &mu_ct_white : &mu_ct_soft);
        }
    }
    mu_ir_text->hidden = 0;
}

static HSD_JObj* mu_fw_joint(int n)
{
    HSD_JObj* j = NULL;
    lb_80011E24(mu_fw_root, &j, n, -1);
    return j;
}

/* The warning is made for the menus' camera (51 away, 41.539 degrees, 4:3); on the select's (130, 25, 1.21667) the same
 * picture is the model this much larger, here halfway to the eye so it is in front of everything. */
static void mu_fw_pose(int seen)
{
    const f32 near = 0.5f, k = seen ? near : 0.001f;
    HSD_JObjSetScaleX(mu_fw_root, 1.3597f * k);
    HSD_JObjSetScaleY(mu_fw_root, 1.4901f * k);
    HSD_JObjSetScaleZ(mu_fw_root, 2.549f * k);
    HSD_JObjSetTranslateZ(mu_fw_root, 130.0f * (1.0f - near));
}

/* Hiding its first joint would leave the parts under it up: it isn't drawn while shut. */
static void mu_fw_draw(HSD_GObj* gobj, intptr_t pass)
{
    if (mu_fw_open || mu_ir_warm != 0) {
        HSD_GObj_JObjCallback(gobj, pass);
    }
}

static void mu_fw_make(void)
{
    HSD_GObj* gobj;
    HSD_Joint* joint;
    HSD_JObj *yes, *no;
    const char* top = "MenMainWarCmn_Top";
    char name[48];
    void* anim[3];
    static const char* const kinds[3] = { "_animjoint", "_matanim_joint", "_shapeanim_joint" };
    int k;
    mu_fw_root = NULL;
    mu_fw_open = 0;
    mu_fw_kept = lbArchive_80016F80(&mu_fw_ar, lbLang_IsSavedLanguageUS() ? "MnMaAll.usd" : "MnMaAll.dat");
    if (mu_fw_ar == NULL) {
        return;
    }
    snprintf(name, sizeof name, "%s_joint", top);
    joint = HSD_ArchiveGetPublicAddress(mu_fw_ar, name);
    for (k = 0; k < 3; k++) {
        snprintf(name, sizeof name, "%s%s", top, kinds[k]);
        anim[k] = HSD_ArchiveGetPublicAddress(mu_fw_ar, name);
    }
    if (joint == NULL) {
        return;
    }
    gobj = GObj_Create(4, 5, 0x80);
    mu_fw_root = HSD_JObjLoadJoint(joint);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_JObjKind, mu_fw_root);
    GObj_SetupGXLink(gobj, mu_fw_draw, 4, 0x80);
    HSD_JObjAddAnimAll(mu_fw_root, anim[0], anim[1], anim[2]);
    HSD_JObjReqAnimAll(mu_fw_root, 9.0f);
    HSD_JObjAnimAll(mu_fw_root);
    HSD_JObjSetFlagsAll(mu_fw_joint(10), JOBJ_HIDDEN);   /* the arrow and the progress bar */
    HSD_JObjSetFlagsAll(mu_fw_joint(11), JOBJ_HIDDEN);
    yes = mu_fw_joint(6);
    no = mu_fw_joint(7);
    if (yes != NULL && no != NULL && lbLang_IsSavedLanguageUS()) {   /* YES on the left, as Erase Data's */
        const f32 x = HSD_JObjGetTranslationX(yes);
        HSD_JObjSetTranslateX(yes, HSD_JObjGetTranslationX(no));
        HSD_JObjSetTranslateX(no, x);
    }
    mu_fw_pose(0);   /* the first frames draw it too small to see: its shaders are ready when it opens */
}

static void mu_fw_shut(void)
{
    mu_mode_free(&mu_fw_text[0]);
    mu_mode_free(&mu_fw_text[1]);
    mu_fw_open = 0;
}

/* A with the hand on a player's own button. 1 when it was one. */
static int mu_fw_try(struct CSSCursorData* cursor)
{
    const int i = cursor->x4;
    if (!mu_ir_on || mu_fw_open || mu_fw_answered || mnCharSel_804D6CF6 != 0 || i > 3 || !mu_fw_offered(i) || !mu_fw_over(cursor, i)) {
        return 0;
    }
    if (mu_fw_root == NULL) {
        lbAudioAx_80024030(3);
        return 1;
    }
    mu_fw_open = 1;
    mu_fw_port = (u8) i;
    mu_fw_pad = cursor->x4;
    mu_fw_yes = 0;
    mu_fw_t = 0;
    mu_mode_last = 0;
    mu_fw_pose(1);
    lbAudioAx_800237A8(0xBC, 0x7F, 0x40);
    return 1;
}

static void mu_fw_write(void)
{
    char line[64], name[32];
    int i, other = -1;
    snprintf(line, sizeof line, "You'll be out until the next one.");
    for (i = 0; i < 4; i++) {
        if (i != mu_fw_port && mu_ir_row[i].on && !mu_ir_row[i].out) {
            other = i;
        }
    }
    if (mu_ir_left(mu_fw_port) == 1 && other >= 0) {
        snprintf(line, sizeof line, "%s will win the run.", mu_ir_name(other, name, sizeof name));
    }
    mu_fw_text[0] = mu_ct_text_new(0.78f, 0.82f, 300.0f, 1);
    mu_fw_text[1] = mu_ct_text_new(0.56f, 0.6f, 300.0f, 1);
    mu_ct_put(mu_fw_text[0], 336.0f, 184.0f, "Forfeit this run?", &mu_ct_white);
    mu_ct_put(mu_fw_text[1], 336.0f, 208.0f, line, &mu_ct_white);
    for (i = 0; i < 2; i++) {
        mu_mode_over(mu_fw_text[i], 0x90);
        mu_fw_text[i]->hidden = 0;
    }
}

/* The words are freed in the next frame. */
static void mu_fw_close(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (mu_fw_text[i] != NULL) {
            mu_fw_text[i]->hidden = 1;
        }
    }
    mu_fw_open = 0;
    mu_fw_answered = 1;
}

static void mu_fw_frame(void)
{
    const u32 trigger = HSD_PadCopyStatus[mu_fw_pad & 3].trigger;
    int dir;
    HSD_JObj *yes, *no;
    mu_fw_answered = 0;
    if (!mu_fw_open) {
        mu_mode_free(&mu_fw_text[0]);
        mu_mode_free(&mu_fw_text[1]);
        return;
    }
    if (!mu_fw_offered(mu_fw_port) || mnCharSel_804D6CF6 != 0) {
        mu_fw_close();   /* the run went on, or ended, meanwhile */
        return;
    }
    if (mu_fw_t < 60) {
        mu_fw_t++;
    }
    dir = mu_mode_dir(mu_fw_pad & 3, HSD_PAD_DPADLEFT, HSD_PAD_DPADRIGHT, 0);
    if (mu_fw_t >= 10) {
        if (dir != 0 && dir != mu_mode_last) {
            mu_fw_yes ^= 1;
            lbAudioAx_80024030(2);
        } else if ((trigger & HSD_PAD_B) || ((trigger & (HSD_PAD_A | HSD_PAD_START)) && !mu_fw_yes)) {
            lbAudioAx_80024030(0);
            mu_fw_close();
            return;
        } else if (trigger & (HSD_PAD_A | HSD_PAD_START)) {
            mu_lobby_forfeit(mu_fw_port);
            lbAudioAx_800237A8(0xBE, 0x7F, 0x40);
            mu_fw_close();
            return;
        }
    }
    mu_mode_last = (s8) dir;
    HSD_JObjReqAnimAll(mu_fw_root, mu_fw_t < 9 ? (f32) mu_fw_t : 9.0f);
    HSD_JObjAnimAll(mu_fw_root);
    yes = mu_fw_joint(6);
    no = mu_fw_joint(7);
    HSD_JObjReqAnimAll(yes, mu_fw_yes ? 1.0f : 0.0f);
    HSD_JObjReqAnimAll(no, mu_fw_yes ? 0.0f : 1.0f);
    HSD_JObjAnimAll(yes);
    HSD_JObjAnimAll(no);
    if (mu_fw_t == 9) {
        mu_fw_write();
    }
}

/* ---- the select's calls ---- */

static void mu_ir_draw(HSD_GObj* gobj, intptr_t pass)
{
    f32 ink[4][3];
    int i, layer;
    (void) gobj;
    if (pass != 2 || !mu_ir_on) {
        return;
    }
    mu_mode_gx();
    mu_mode_px_x = MU_CT_PX_X;
    if (mu_ir_warm != 0) {   /* each kind of draw at no alpha, so its shader is built with the select */
        static const f32 none[3] = { 0.0f, 0.0f, 0.0f };
        mu_ir_warm--;
        if (mu_ir_bind(mu_ir_tex(1, 0))) {
            mu_ir_look_panel(none, none, 0.0f, 0.0f);
            mu_mode_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        }
        if (mu_ir_bind(mu_ir_tex(1, 1))) {
            mu_mode_look(MU_ML_BOTH, 0.0f, 0.0f, 0.0f, 0.0f);
            mu_mode_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        }
        if (mu_ir_letters != NULL) {
            mu_ir_bind_made(mu_ir_letters, MU_IR_LETTERS_H, GX_TF_IA8);
            mu_ir_scale2(1);
            mu_ir_look_name(none, 0.0f, 0.0f);
            mu_mode_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
            mu_ir_scale2(0);
        }
    }
    for (i = 0; i < 4; i++) {
        if (mu_ir_row[i].on) {
            mu_ir_color(i, ink[i]);
        }
    }
    for (layer = 0; layer < 3; layer++) {
        mu_ir_scale2(layer == 2);
        for (i = 0; i < 4; i++) {
            if (mu_ir_row[i].on) {
                mu_ir_layer(i, layer, ink[i]);
            }
        }
    }
    mu_ir_scale2(0);
    for (i = 0; i < 4; i++) {
        if (mu_ir_row[i].on) {
            mu_ir_round(i, ink[i]);
        }
    }
    mu_fw_buttons();
    mu_ip_draw();
    mu_mode_px_x = MU_MODE_PX;
    HSD_StateInvalidate(-1);
}

/* With the select's texts (mu_lobby_windows_make), and gone with them. */
static void mu_ir_text_make(void)
{
    mu_ir_text = NULL;
    mu_fw_text[0] = mu_fw_text[1] = NULL;
    memset(mu_ip_text, 0, sizeof mu_ip_text);
    mu_ir_text_is = 0;
    mu_ip_text_is = 0;
    mu_ir_carrier = mu_lobby_text_ctx_set ? HSD_SisLib_803A6754(0, mu_lobby_text_ctx) : NULL;
    if (mu_ir_carrier != NULL && mu_ir_carrier->entity != NULL) {
        mu_ir_carrier->hidden = 1;
        mu_ir_carrier->entity->render_cb = mu_ir_draw;
    }
}

static void mu_ir_text_drop(void)
{
    mu_ir_carrier = mu_ir_text = mu_fw_text[0] = mu_fw_text[1] = NULL;
    memset(mu_ip_text, 0, sizeof mu_ip_text);
    mu_ip_text_is = 0;
    mu_ir_text_is = 0;
    if (mu_fw_open) {
        mu_fw_shut();
    }
}

static void mu_ir_begin(void)
{
    int i;
    mu_ir_load();
    mu_ir_on = 1;
    mu_ir_coin_seen = 0;
    mu_ir_grid(1);
    for (i = 0; i < 4; i++) {   /* a coin in a hand: the hand lets go, nobody picks */
        struct CSSCursorData* c = mnCharSel_804A0BC0[i];
        if (c != NULL && c->x5 == 1) {
            c->x5 = 2;
        }
        if (mnCharSel_804A0BD0[i] != NULL) {
            mnCharSel_804A0BD0[i]->x5 = 0;
        }
    }
}

static void mu_ir_enter(void)   /* a room's select starts */
{
    mu_ir_t = 0;
    mu_ir_step = 0;
    mu_ir_on = mu_ip_on = mu_ir_loaded = mu_ir_saved = 0;
    mu_ir_letters = mu_ir_tile = NULL;
    mu_fw_ar = NULL;
    mu_fw_root = NULL;
    mu_fw_open = 0;
    mu_ir_note[0] = 0;
    if (mu_ir_over == 2) {   /* the win was left behind: straight on to the new lines */
        mu_ir_over = 0;
        mu_ir_known = 0;
    }
    if (mu_ir_wanted()) {
        mu_ir_begin();
    } else {
        mu_ir_known = 0;
    }
}

static void mu_ir_frame(void)
{
    int i;
    if (mu_ir_wanted() != mu_ir_on) {
        if (!mu_ir_on) {
            mu_ir_t = MU_IR_BACK;
            mu_ir_known = 0;
            mu_ir_begin();
        } else {
            mu_ip_on = 0;
            mu_ip_drop();
            mu_ip_words_free();
            mu_ir_grid(0);
            mu_ir_coins_back();
            mu_mode_free(&mu_ir_text);
            mu_ir_text_is = 0;
            if (mu_fw_open) {
                mu_fw_shut();
            }
            mu_ir_on = mu_ir_known = mu_ir_step = mu_ir_over = 0;
            mu_ir_note[0] = 0;
            for (i = 0; i < 4; i++) {
                mu_ir_row[i].on = 0;
            }
            mu_ir_geo = 0;
        }
    }
    if (!mu_ir_on) {
        return;
    }
    if (mu_ir_t < 1000) {
        mu_ir_t++;
    }
    mu_ir_pulse = (u8) ((mu_ir_pulse + 1) % 110);
    if (!mu_ip_on && mu_lobby.iron_picking && mu_ir_over == 0 && !mu_ir_step &&
        (!mu_ir_known || mu_lobby.iron_end_serial == mu_ir_end))   /* (the last run's end is seen first) */
    {
        mu_ip_go(1);
    } else if (mu_ip_on && !mu_lobby.iron_picking) {
        mu_ip_go(0);
        lbAudioAx_80024030(1);
    }
    if (mu_ip_on) {
        mu_ip_drop();
        mu_ip_words();
        mu_fw_words();
        mu_fw_frame();
        return;
    }
    if (mu_lobby.phase == 1) {   /* the room is on its way to the match: the lines as they are */
        if (!mu_ir_known || !mu_ir_rests()) {
            mu_ir_step = mu_ir_over = 0;
            mu_ir_serial = mu_lobby.iron_serial;
            mu_ir_end = mu_lobby.iron_end_serial;
            mu_ir_known = 1;
            for (i = 0; i < 4; i++) {
                mu_ir_row[i].on = 0;
                if (i < mu_lobby.ports && mu_lobby.iron[i].on) {
                    mu_ir_take(i, &mu_lobby.iron[i], 0, 0);
                }
            }
        }
    } else {
        mu_ir_sync();
    }
    mu_ir_steps();
    mu_ir_place();
    mu_ir_rows();
    /* START goes past the win, once its words are up. */
    if (mu_ir_over == 2 && mu_sfx_t > MU_WIN_WORD_REST && mu_sfx_t < MU_WIN_WORD_OUT0) {
        for (i = 0; i < 4; i++) {
            if ((i == mu_lobby.local_port || mu_lobby_guest(i)) && (HSD_PadCopyStatus[i].trigger & HSD_PAD_START)) {
                mu_sfx_t = MU_WIN_WORD_OUT0;
            }
        }
    }
    mu_ip_words();
    mu_fw_words();
    mu_fw_frame();
}
