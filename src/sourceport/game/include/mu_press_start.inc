/* The Training CE events' character select for several players: PRESS START ports. Included by mn/mncharsel.c.
 *
 * The event's own one-player screen, with VS mode's doors for the ports that are open. A free port shows only Tournament
 * mode's PRESS START (GmTou4p, model 8) in its colour, which takes turns with ADD CPU where the event takes CPUs. START on
 * that port's controller opens the door with the hand and coin on it (vanilla's door motion and sound); a hand on the sign
 * and A opens it for a CPU; START takes a CPU's port. With two players the second is at the far end. With a lobby open the
 * signs say INVITE too, and A opens a window of its players: mu_event_select.inc, included at the end.
 * docs/training-ce-multiplayer-2026-12-22.md; the mockup: tools/melee_mockup/examples/training-select/. */

int mu_tmce_ev_css_ports(int* cpus);
float mu_tmce_ev_css_cut(void);
extern const char* mu_test_getenv(const char* name);

#define MU_PS_STEP 15.4f                    /* from one door to the next */
#define MU_PS_AWAY 1000.0f                  /* a door that isn't there */
#define MU_PS_X(slot) (-23.14f + MU_PS_STEP * (f32) (slot))
#define MU_PS_Y (-13.7f)
#define MU_PS_SX 1.12f                      /* Tournament mode's camera to this one's */
#define MU_PS_SY 1.226f
#define MU_PS_TURN 10                       /* frames the words take to turn over */
#define MU_PS_HOLD_PRESS 150
#define MU_PS_HOLD_OTHER 90
#define MU_PS_W 80
#define MU_PS_H 32
#define MU_PS_RING 98

/* (ICON: an asked player's stock icon stands in the ring, drawn by mu_event_select.inc; NONE: the ring alone) */
enum { MU_PS_PRESS, MU_PS_ADD, MU_PS_INVITE, MU_PS_BOTH, MU_PS_CPU, MU_PS_JOINED, MU_PS_LEFT, MU_PS_WORDS,
       MU_PS_ICON = MU_PS_WORDS, MU_PS_NONE };
typedef struct {
    HSD_JObj* sign;     /* the ring with the words it has now, and the big word */
    HSD_JObj* ring;     /* the ring with the words it had, while they change */
    u8 word, next, from, turn;
    f32 glow, spin, rate;
} MuPsSign;
/* How a sign stands (the room's select moves it: mu_room_ports.inc). */
typedef struct {
    u8 go;              /* 0 at rest, 1 somebody comes in, 2 goes out */
    u8 cpu;             /* and it is a CPU */
    f32 stand, size;    /* the ring: 0 lying as the disc has it, 1 facing; its size */
    f32 alpha;          /* how much of the ring there is */
    f32 dim, red;       /* an asked port's is .8 as bright; 1 when the answer was no */
} MuPsLook;

static u8 mu_ps_on;
static int mu_ps_max, mu_ps_cpus, mu_ps_partner;   /* (mu_ps_cpus: how many CPUs there may be) */
static HSD_JObj* mu_ps_top;
static MuPsSign mu_ps_sign[4];
static HSD_Archive* mu_ps_archive;
#define MU_PS_PARTS 10
static f32 mu_ps_base[4][MU_PS_PARTS];   /* vanilla's places for a door's parts */
static u8 mu_ps_based;
static u8 mu_ps_fresh[4];    /* the coin is still where the door opened */
static u8 mu_ps_new[4];      /* joined this frame: that START doesn't start the match */
static u32 mu_ps_clock;
static f32 mu_ps_ring_alpha;
static u8 mu_ps_words_ok;
static u8 mu_ps_word_px[MU_PS_WORDS][MU_PS_W * MU_PS_H] __attribute__((aligned(32)));
static u8 mu_ps_ring_px[MU_PS_WORDS][104 * 100] __attribute__((aligned(32)));
static struct HSD_ImageDesc mu_ps_word_desc[MU_PS_WORDS] __attribute__((aligned(32)));
static struct HSD_ImageDesc mu_ps_ring_desc[MU_PS_WORDS] __attribute__((aligned(32)));
static struct HSD_ImageDesc *mu_ps_press_desc, *mu_ps_press_ring;   /* the disc's own */

/* mu_event_select.inc */
static u8 mu_ps_net;                              /* a lobby is open: its players can be asked */
static u8 mu_iw_open;                             /* the invite window: the hands wait */
static int mu_ps_room(void);                      /* this select is a lobby room's */
static int mu_ps_asked(int i);                    /* port i waits for somebody's answer */
static int mu_ps_room_cursor(struct CSSCursorData* c, HSD_JObj* jobj);
static void mu_ps_room_screen(PlayerInitData* p);
static void mu_iw_press(struct CSSCursorData* c, int door);
static void mu_iw_load(void);
static int mu_lobby_event_select(void);           /* a room plays the event this select is of */
static int mu_cp_on(int i);                       /* one of this PC's guests is choosing port i */
/* mu_room_ports.inc: a lobby room's own select (VS mode's), its ports like this one's */
static int mu_rp_there(int i);                    /* port i's door is in its place */
static int mu_rp_owner(void);
static int mu_rp_cursor(struct CSSCursorData* c, HSD_JObj* jobj);

static const f32 mu_ps_colour[4][3] = {
    { 1.0f, 0.3f, 0.3f }, { 0.36f, 0.5f, 1.0f }, { 1.0f, 0.8f, 0.16f }, { 0.26f, 0.88f, 0.34f }
};
static const f32 mu_ps_grey[3] = { 0.74f, 0.74f, 0.78f };

static int mu_ps_slot(int i)
{
    if (mu_ps_max != 2) {
        return i;
    }
    return i == mnCharSel_804D6CF0 ? 0 : i == mu_ps_partner ? 3 : i;
}

static int mu_ps_usable(int i)
{
    if (mu_rp_on) {
        return i < mu_lobby.ports;
    }
    return mu_ps_max != 2 || i == mnCharSel_804D6CF0 || i == mu_ps_partner;
}

static int mu_ps_free(int i)
{
    return mu_ps_usable(i) && !mu_ps_asked(i) && mnCharSel_803F0DFC.doors[i].p_kind == 3 &&
           (mu_rp_on || mnCharSel_803F0DFC.doors[i].dooranim_timer == 0);
}

/* ---- the words the sign hasn't got, and the ring's, from the disc's own pictures ---- */

static u8* mu_ps_texel(void* px, int w, int x, int y)   /* IA4: tiles of 8 x 4, alpha in the high half */
{
    return (u8*) px + (y / 4 * ((w + 7) / 8) + x / 8) * 32 + y % 4 * 8 + x % 8;
}

static void mu_ps_grow(u8* q, int w, int h, int corners)
{
    static u8 was[MU_PS_RING * MU_PS_RING];
    int x, y, dx, dy;
    memcpy(was, q, w * h);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            for (dy = -1; dy <= 1; dy++) {
                for (dx = -1; dx <= 1; dx++) {
                    const int sx = x + dx, sy = y + dy;
                    if ((corners || dx == 0 || dy == 0) && sx >= 0 && sx < w && sy >= 0 && sy < h) {
                        q[y * w + x] |= was[sy * w + sx];
                    }
                }
            }
        }
    }
}

/* P, A, T and E are the sign's; the others, which it hasn't got, are drawn on its grid (the top bit is the left column). */
static void mu_ps_word_make(int word, void* sign)
{
    static const char drawn[] = "DCUINVJOLF";
    static const u8 wide[] = { 14, 14, 14, 6, 15, 17, 11, 13, 12, 12 };
    static const u32 rows[10][11] = {
        { 0x3FFC, 0x3FFE, 0x3F1F, 0x3F0F, 0x3F0F, 0x3F0F, 0x3F0F, 0x3F0F, 0x3F1F, 0x3FFE, 0x3FFC },
        { 0x0FFF, 0x1FFF, 0x3F00, 0x3F00, 0x3E00, 0x3E00, 0x3E00, 0x3F00, 0x3F00, 0x1FFF, 0x07FF },
        { 0x3E1F, 0x3E1F, 0x3E1F, 0x3E1F, 0x3E1F, 0x3E1F, 0x3E1F, 0x3E1F, 0x3F3F, 0x1FFE, 0x0FFC },
        { 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F },
        { 0x7C0F, 0x7E0F, 0x7F0F, 0x7F8F, 0x7FCF, 0x7FCF, 0x7BFF, 0x79FF, 0x78FF, 0x787F, 0x783F },
        { 0x1F01F, 0x1F01F, 0x0F83E, 0x0F83E, 0x07C7C, 0x07C7C, 0x03EF8, 0x03FF8, 0x01FF0, 0x01FF0, 0x00FE0 },
        { 0x001F, 0x001F, 0x001F, 0x001F, 0x001F, 0x001F, 0x001F, 0x07DF, 0x07FF, 0x03FE, 0x01FC },
        { 0x07FC, 0x0FFE, 0x1F1F, 0x1F1F, 0x1F1F, 0x1F1F, 0x1F1F, 0x1F1F, 0x1F1F, 0x0FFE, 0x07FC },
        { 0x0FC0, 0x0FC0, 0x0FC0, 0x0FC0, 0x0FC0, 0x0FC0, 0x0FC0, 0x0FC0, 0x0FFF, 0x0FFF, 0x0FFF },
        { 0x0FFF, 0x0FFF, 0x0FFF, 0x0FC0, 0x0FFE, 0x0FFE, 0x0FFE, 0x0FC0, 0x0FC0, 0x0FC0, 0x0FC0 },
    };
    static const char* const says[MU_PS_WORDS][2] = { { "", "" }, { "ADD", "CPU" }, { "INVITE", "" }, { "INVITE", "CPU" },
                                                      { "CPU", "" }, { "JOINED", "" }, { "LEFT", "" } };
    const char* const* lines = says[word];
    static u8 on[MU_PS_W * MU_PS_H], dark[MU_PS_W * MU_PS_H], soft[MU_PS_W * MU_PS_H];
    int l, k, x, y;
    memset(on, 0, sizeof on);
    for (l = 0; l < 2; l++) {
        const int top = lines[1][0] == 0 ? 10 : l == 0 ? 2 : 19;
        int at = 0, pass;
        for (pass = 0; pass < 2; pass++)   /* how wide the line is, then the line in the middle */
        for (at = pass == 0 ? 0 : (MU_PS_W + 1 - (at - 1)) / 2, k = 0; lines[l][k] != 0; k++) {
            const char c = lines[l][k];
            const char* own = strchr(drawn, c);
            const int w = own != NULL ? wide[own - drawn] : c == 'A' ? 17 : c == 'E' ? 13 : 14;
            if (pass == 0) {
                at += w + 1;
                continue;
            }
            for (y = 0; y < 11; y++) {
                for (x = 0; x < w; x++) {
                    int lit;
                    if (c == 'P') {
                        lit = (*mu_ps_texel(sign, MU_PS_W, 4 + x, 2 + y) & 15) > 8;
                    } else if (c == 'A') {
                        lit = (*mu_ps_texel(sign, MU_PS_W, 30 + x, 19 + y) & 15) > 8 && !(x < 3 && y < 4);
                    } else if (c == 'T') {
                        lit = (*mu_ps_texel(sign, MU_PS_W, 18 + x, 19 + y) & 15) > 8 && !(x > 10 && y > 2);
                    } else if (c == 'E') {
                        lit = (*mu_ps_texel(sign, MU_PS_W, 34 + x, 2 + y) & 15) > 8;
                    } else {
                        lit = rows[own - drawn][y] >> (w - 1 - x) & 1;
                    }
                    if (lit) {
                        on[(top + y) * MU_PS_W + at + x] = 1;
                    }
                }
            }
            at += w + 1;
        }
    }
    memcpy(dark, on, sizeof on);
    mu_ps_grow(dark, MU_PS_W, MU_PS_H, 1);
    memcpy(soft, dark, sizeof dark);
    mu_ps_grow(soft, MU_PS_W, MU_PS_H, 0);
    for (y = 0; y < MU_PS_H; y++) {
        for (x = 0; x < MU_PS_W; x++) {
            const int i = y * MU_PS_W + x;
            *mu_ps_texel(mu_ps_word_px[word], MU_PS_W, x, y) = (u8) ((dark[i] ? 0xF0 : soft[i] ? 0x80 : 0) | (on[i] ? 15 : 4));
        }
    }
}

/* The ring's letters, in its own narrow serif capitals, 13 high (y down): their width, then their shapes one after the
 * other. r: a box; p: corners; e, x: an oval put in, taken out, within the box after it. */
typedef struct { char kind; u8 n; f32 v[10]; } MuPsShape;
static const MuPsShape mu_ps_shapes[] = {
    /* I */
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 0.0f, 11.8f, 4.3f, 13.0f } },
    /* L */
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 0.0f, 11.8f, 4.3f, 13.0f } },
    { 'r', 4, { 0.0f, 11.8f, 7.6f, 13.0f } },
    { 'p', 6, { 7.6f, 8.8f, 7.6f, 13.0f, 5.6f, 13.0f } },
    /* F */
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 0.0f, 11.8f, 4.3f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 7.6f, 1.2f } },
    { 'p', 6, { 7.6f, 0.0f, 7.6f, 4.0f, 5.6f, 0.0f } },
    { 'r', 4, { 3.0f, 5.7f, 5.8f, 6.9f } },
    { 'r', 4, { 5.0f, 4.4f, 6.0f, 8.2f } },
    /* E */
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 0.0f, 11.8f, 4.3f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 7.6f, 1.2f } },
    { 'p', 6, { 7.6f, 0.0f, 7.6f, 4.0f, 5.6f, 0.0f } },
    { 'r', 4, { 3.0f, 5.7f, 5.8f, 6.9f } },
    { 'r', 4, { 5.0f, 4.4f, 6.0f, 8.2f } },
    { 'r', 4, { 0.0f, 11.8f, 7.6f, 13.0f } },
    { 'p', 6, { 7.6f, 9.0f, 7.6f, 13.0f, 5.6f, 13.0f } },
    /* D */
    { 'e', 8, { -2.5f, 0.0f, 8.2f, 13.0f, 2.0f, 0.0f, 9.0f, 13.0f } },
    { 'x', 8, { -0.5f, 1.2f, 5.5f, 11.8f, 3.5f, 0.0f, 9.0f, 13.0f } },
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 0.0f, 11.8f, 4.3f, 13.0f } },
    /* P */
    { 'e', 8, { -1.5f, 0.0f, 7.8f, 7.6f, 2.4f, 0.0f, 9.0f, 8.0f } },
    { 'x', 8, { 0.8f, 1.2f, 5.1f, 6.4f, 3.5f, 0.0f, 9.0f, 8.0f } },
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 0.0f, 11.8f, 4.3f, 13.0f } },
    /* O */
    { 'e', 8, { 0.0f, 0.0f, 8.0f, 13.0f, 0.0f, 0.0f, 9.0f, 13.0f } },
    { 'x', 8, { 2.7f, 1.1f, 5.3f, 11.9f, 0.0f, 0.0f, 9.0f, 13.0f } },
    /* C */
    { 'e', 8, { 0.0f, 0.0f, 8.2f, 13.0f, 0.0f, 0.0f, 7.6f, 13.0f } },
    { 'x', 8, { 2.7f, 1.1f, 6.6f, 11.9f, 0.0f, 0.0f, 9.0f, 13.0f } },
    { 'x', 8, { 4.0f, 3.0f, 12.0f, 10.4f, 5.2f, 4.2f, 9.0f, 9.0f } },
    { 'r', 4, { 6.5f, 0.4f, 7.7f, 4.3f } },
    /* U */
    { 'e', 8, { 0.8f, 5.0f, 7.2f, 13.0f, 0.0f, 9.0f, 9.0f, 13.0f } },
    { 'x', 8, { 3.5f, 5.0f, 5.9f, 11.8f, 0.0f, 9.0f, 9.0f, 13.0f } },
    { 'r', 4, { 0.8f, 0.0f, 3.5f, 9.0f } },
    { 'r', 4, { 5.9f, 0.0f, 7.2f, 9.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.3f, 1.2f } },
    { 'r', 4, { 5.0f, 0.0f, 8.2f, 1.2f } },
    /* N */
    { 'r', 4, { 1.0f, 0.0f, 2.2f, 13.0f } },
    { 'r', 4, { 6.2f, 0.0f, 7.4f, 13.0f } },
    { 'p', 8, { 0.4f, 0.0f, 3.4f, 0.0f, 7.4f, 13.0f, 5.6f, 13.0f } },
    { 'r', 4, { 0.0f, 11.8f, 3.2f, 13.0f } },
    { 'r', 4, { 5.2f, 0.0f, 8.4f, 1.2f } },
    { 'r', 4, { 0.0f, 0.0f, 2.0f, 1.2f } },
    /* V */
    { 'p', 10, { 0.8f, 0.0f, 3.8f, 0.0f, 5.3f, 9.0f, 4.5f, 13.0f, 3.7f, 13.0f } },
    { 'p', 8, { 6.0f, 0.0f, 7.4f, 0.0f, 4.7f, 13.0f, 3.9f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 4.4f, 1.2f } },
    { 'r', 4, { 5.2f, 0.0f, 8.2f, 1.2f } },
    /* A */
    { 'p', 10, { 3.6f, 0.0f, 4.6f, 0.0f, 7.6f, 13.0f, 4.7f, 13.0f, 3.2f, 4.0f } },
    { 'p', 8, { 3.6f, 0.0f, 4.4f, 1.0f, 2.2f, 13.0f, 0.9f, 13.0f } },
    { 'r', 4, { 2.0f, 7.8f, 5.4f, 9.0f } },
    { 'r', 4, { 0.0f, 11.8f, 3.2f, 13.0f } },
    { 'r', 4, { 4.2f, 11.8f, 8.4f, 13.0f } },
    /* T */
    { 'r', 4, { 2.7f, 0.0f, 5.3f, 13.0f } },
    { 'r', 4, { 0.0f, 0.0f, 8.0f, 1.2f } },
    { 'p', 6, { 0.0f, 0.0f, 0.0f, 4.0f, 1.8f, 0.0f } },
    { 'p', 6, { 8.0f, 0.0f, 8.0f, 4.0f, 6.2f, 0.0f } },
    { 'r', 4, { 1.6f, 11.8f, 6.4f, 13.0f } },
    /* J */
    { 'e', 8, { 0.0f, 6.0f, 5.8f, 13.0f, 0.0f, 9.0f, 9.0f, 13.0f } },
    { 'x', 8, { 1.5f, 6.0f, 3.2f, 11.8f, 0.0f, 9.0f, 9.0f, 13.0f } },
    { 'e', 8, { 0.0f, 7.6f, 2.6f, 10.4f, 0.0f, 0.0f, 9.0f, 13.0f } },
    { 'r', 4, { 3.1f, 0.0f, 5.8f, 9.6f } },
    { 'r', 4, { 2.0f, 0.0f, 7.0f, 1.2f } },
};
static const struct { char c; f32 w; u8 at, n; } mu_ps_serif[] = {
    { 'I', 4.3f, 0, 3 },
    { 'L', 7.6f, 3, 5 },
    { 'F', 7.6f, 8, 7 },
    { 'E', 7.6f, 15, 9 },
    { 'D', 8.2f, 24, 5 },
    { 'P', 7.8f, 29, 5 },
    { 'O', 8.0f, 34, 2 },
    { 'C', 7.8f, 36, 4 },
    { 'U', 8.2f, 40, 6 },
    { 'N', 8.4f, 46, 6 },
    { 'V', 8.2f, 52, 4 },
    { 'A', 8.4f, 56, 5 },
    { 'T', 8.0f, 61, 5 },
    { 'J', 7.0f, 66, 5 },
};

static int mu_ps_in_shape(const MuPsShape* s, f32 x, f32 y)
{
    const f32* v = s->v;
    int i, j, in = 0;
    if (s->kind == 'r') {
        return x >= v[0] && x < v[2] && y >= v[1] && y < v[3];
    }
    if (s->kind == 'p') {
        for (i = 0, j = s->n - 2; i < s->n; j = i, i += 2) {
            if ((v[i + 1] > y) != (v[j + 1] > y) && x < v[i] + (v[j] - v[i]) * (y - v[i + 1]) / (v[j + 1] - v[i + 1])) {
                in = !in;
            }
        }
        return in;
    }
    if (x < v[4] || x >= v[6] || y < v[5] || y >= v[7]) {
        return 0;
    }
    x = (2.0f * x - v[0] - v[2]) / (v[2] - v[0]);
    y = (2.0f * y - v[1] - v[3]) / (v[3] - v[1]);
    return x * x + y * y <= 1.0f;
}

/* A word on one of the ring's two pieces, its middle turned `middle` radians clockwise from the right: how much of each
 * pixel it covers, in 16ths. */
static void mu_ps_ring_word(u8* cover, const char* word, f32 middle)
{
    const f32 gap = strlen(word) < 6 ? 2.6f : 1.3f;
    f32 at = gap;
    int k, n, x, y, i;
    for (k = 0; word[k] != 0; k++) {
        for (n = 0; mu_ps_serif[n].c != word[k]; n++) {
        }
        at -= mu_ps_serif[n].w + gap;
    }
    for (at *= 0.5f, k = 0; word[k] != 0; k++) {
        f32 w, turn, ox, oy;
        for (n = 0; mu_ps_serif[n].c != word[k]; n++) {
        }
        w = mu_ps_serif[n].w;
        turn = middle + (at + w * 0.5f) / 39.6f;
        ox = cosf(turn);
        oy = sinf(turn);
        at += w + gap;
        for (y = (int) (39.0f + 40.0f * oy); y < 59 + (int) (40.0f * oy); y++) {
            for (x = (int) (39.0f + 40.0f * ox); x < 59 + (int) (40.0f * ox); x++) {
                for (i = 0; i < 16 && x >= 0 && x < MU_PS_RING && y >= 0 && y < MU_PS_RING; i++) {
                    const f32 px = (f32) x + ((f32) (i & 3) + 0.5f) * 0.25f - 49.0f;
                    const f32 py = (f32) y + ((f32) (i >> 2) + 0.5f) * 0.25f - 49.0f;
                    const f32 lx = w * 0.5f - px * oy + py * ox, ly = 46.5f - px * ox - py * oy;   /* outward is up */
                    int q, on = 0;
                    for (q = mu_ps_serif[n].at; q < mu_ps_serif[n].at + mu_ps_serif[n].n; q++) {
                        if (mu_ps_in_shape(&mu_ps_shapes[q], lx, ly)) {
                            on = mu_ps_shapes[q].kind != 'x';
                        }
                    }
                    if (on && cover[y * MU_PS_RING + x] < 16) {
                        cover[y * MU_PS_RING + x]++;
                    }
                }
            }
        }
    }
}

/* The ring for each of the other words: its own PRESS START covered with its pieces' grey, then the letters. */
static void mu_ps_ring_make(void* ring)
{
    static const char* const says[MU_PS_WORDS][2] = { { "", "" }, { "ADD", "CPU" }, { "INVITE", "INVITE" },
                                                      { "INVITE", "CPU" }, { "CPU", "CPU" }, { "JOINED", "JOINED" },
                                                      { "LEFT", "LEFT" } };
    static u8 edge[MU_PS_RING * MU_PS_RING], cover[MU_PS_RING * MU_PS_RING];
    const u8 plain = *mu_ps_texel(ring, MU_PS_RING, 8, MU_PS_RING / 2);
    int x, y, w;
    for (y = 0; y < MU_PS_RING; y++) {
        for (x = 0; x < MU_PS_RING; x++) {
            edge[y * MU_PS_RING + x] = (*mu_ps_texel(ring, MU_PS_RING, x, y) >> 4) < 4;
        }
    }
    mu_ps_grow(edge, MU_PS_RING, MU_PS_RING, 0);
    mu_ps_grow(edge, MU_PS_RING, MU_PS_RING, 0);
    for (w = MU_PS_ADD; w < MU_PS_WORDS; w++) {
        memset(cover, 0, sizeof cover);
        mu_ps_ring_word(cover, says[w][0], -0.9773844f);
        mu_ps_ring_word(cover, says[w][1], 0.9773844f);
        memcpy(mu_ps_ring_px[w], ring, sizeof mu_ps_ring_px[w]);
        for (y = 0; y < MU_PS_RING; y++) {
            for (x = 0; x < MU_PS_RING; x++) {
                const f32 dx = (f32) x - 48.5f, dy = (f32) y - 48.5f, r = dx * dx + dy * dy;
                const int at = y * MU_PS_RING + x;
                if (r > 32.8f * 32.8f && r < 47.2f * 47.2f && dx > -20.0f && !edge[at]) {
                    const int a = plain >> 4;
                    *mu_ps_texel(mu_ps_ring_px[w], MU_PS_RING, x, y) =
                        (u8) ((a + ((15 - a) * cover[at] + 8) / 16) << 4 | (plain & 15));
                }
            }
        }
    }
}

static HSD_MObj* mu_ps_mobj(HSD_JObj* root, int joint)
{
    HSD_JObj* j = NULL;
    HSD_DObj* d;
    lb_80011E24(root, &j, joint, -1);
    d = j != NULL ? HSD_JObjGetDObj(j) : NULL;
    return d != NULL ? d->mobj : NULL;
}

static void mu_ps_hide_joint(HSD_JObj* root, int joint)
{
    HSD_JObj* j = NULL;
    lb_80011E24(root, &j, joint, -1);
    if (j != NULL) {
        HSD_JObjSetFlags(j, JOBJ_HIDDEN);
    }
}

static void mu_ps_pictures(HSD_JObj* sign)
{
    HSD_MObj* word = mu_ps_mobj(sign, 4);
    HSD_MObj* ring = mu_ps_mobj(sign, 3);
    struct HSD_ImageDesc *w, *r;
    int i;
    if (mu_ps_words_ok || word == NULL || ring == NULL || word->tobj == NULL || ring->tobj == NULL) {
        return;
    }
    w = word->tobj->imagedesc;
    r = ring->tobj->imagedesc;
    mu_ps_ring_alpha = ring->mat->alpha;
    if (w == NULL || r == NULL || w->format != GX_TF_IA4 || w->width != MU_PS_W || w->height != MU_PS_H ||
        r->format != GX_TF_IA4 || r->width != MU_PS_RING || r->height != MU_PS_RING)
    {
        return;   /* another disc's sign: it says PRESS START throughout */
    }
    mu_ps_ring_make(DP(r->image_ptr));
    mu_ps_press_desc = w;
    mu_ps_press_ring = r;
    for (i = MU_PS_ADD; i < MU_PS_WORDS; i++) {
        mu_ps_word_make(i, DP(w->image_ptr));
        mu_ps_word_desc[i] = *w;
        DISC_SET(mu_ps_word_desc[i].image_ptr, mu_ps_word_px[i]);
        mu_ps_ring_desc[i] = *r;
        DISC_SET(mu_ps_ring_desc[i].image_ptr, mu_ps_ring_px[i]);
    }
    mu_ps_words_ok = 1;
}

/* ---- narrower doors (the Training Lab's: Import and Hazards stand between the second and the third) ----
 * A door is narrowed by moving the right half of each part in, so no line, corner or letter is squeezed; the pictures'
 * coordinates move with them, so a picture is cut at its side. The portrait shows the middle of its width, or the side
 * the fighter's face is on. The parts share the select's vertices, so each narrowed one gets its own.
 * docs/training-ce-multiplayer-2026-12-22.md */

/* A port's left edge here, where vanilla's are 15.4 apart from -30.2. */
static const f32 mu_ps_left[4] = { -30.2f, -17.7f, 6.3f, 18.8f };

enum { MU_PS_CUT_RIGHT, MU_PS_CUT_HALF, MU_PS_CUT_WORD, MU_PS_CUT_TRACK, MU_PS_CUT_PLATE };   /* how a part is narrowed */

static f32 mu_ps_track(void)   /* the CPU level's track is 11.58 wide */
{
    return (11.58f - mu_ps_cut) / 11.58f;
}

static f32 mu_ps_cut_x(f32 x, int how, int i)
{
    switch (how) {
    case MU_PS_CUT_RIGHT:
        return x > 7.1f ? x - mu_ps_cut : x;
    case MU_PS_CUT_HALF:
        return x > 0.5f ? x - mu_ps_cut * 0.5f : x < -0.5f ? x + mu_ps_cut * 0.5f : x;
    case MU_PS_CUT_WORD:
        return x + mu_ps_cut * 0.5f;
    case MU_PS_CUT_TRACK:
        return x * mu_ps_track();
    default:   /* the name plates: one joint's four parts, each at its own door */
        return (x > -23.1f + 15.4f * (f32) i ? x - mu_ps_cut : x) + mu_ps_left[i] - (-30.2f + 15.4f * (f32) i);
    }
}

static f32 mu_ps_be_f32(const u8* p)
{
    union { u32 u; f32 f; } v;
    v.u = (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
    return v.f;
}

/* One mesh, its places and picture coordinates taken out of the shared ones: every vertex its own. */
static void mu_ps_cut_mesh(HSD_PObj* p, int how, int i)
{
    HSD_VtxDescList* d;
    HSD_VtxDescList* mine;
    HSD_VtxDescList *pos = NULL, *tex = NULL;
    const int size = p->n_display * 32;
    int n_desc = 0, stride = 0, at_pos = 0, at_tex = 0, n = 0, pass, k, q;
    f32 xa = 0.0f, xb = 0.0f, ua = 0.0f, ub = 0.0f;
    u8 *out, *xyz, *uv, *raw;
    for (d = p->verts; d->attr != GX_VA_NULL; d++, n_desc++) {
        if (d->attr == GX_VA_POS && d->attr_type == GX_INDEX16 && d->comp_type == GX_F32 && d->comp_cnt == GX_POS_XYZ) {
            pos = d;
            at_pos = stride;
            stride += 2;
        } else if (d->attr == GX_VA_TEX0 && d->attr_type == GX_INDEX8 && d->comp_type == GX_S16 && d->comp_cnt == GX_TEX_ST) {
            tex = d;
            at_tex = stride;
            stride += 1;
        } else if (d->attr_type == GX_INDEX8 || (d->attr_type == GX_DIRECT && d->attr <= GX_VA_TEX7MTXIDX)) {
            stride += 1;
        } else if (d->attr_type == GX_INDEX16) {
            stride += 2;
        } else if (d->attr_type == GX_DIRECT && d->attr == GX_VA_CLR0 && d->comp_type <= GX_RGBA8) {
            static const u8 bytes[6] = { 2, 3, 4, 2, 3, 4 };
            stride += bytes[d->comp_type];
        } else {
            return;   /* another disc's: left as it is */
        }
    }
    if (pos == NULL) {
        return;
    }
    for (k = 0; k + 3 <= size && p->display[k] != 0; k += 3 + q * stride) {
        q = p->display[k + 1] << 8 | p->display[k + 2];
        n += q;
    }
    if (n == 0 || n > 255 || k > size) {
        return;
    }
    raw = HSD_MemAlloc(size + 32 + n * 16 + (n_desc + 1) * (int) sizeof *mine + 32);
    if (raw == NULL) {
        return;
    }
    out = (u8*) (((uintptr_t) raw + 31) & ~(uintptr_t) 31);
    xyz = out + size;
    uv = xyz + n * 12;
    mine = (HSD_VtxDescList*) (uv + n * 4);
    memcpy(out, p->display, (size_t) size);
    memcpy(mine, p->verts, (size_t) (n_desc + 1) * sizeof *mine);
    for (pass = 0; pass < 2; pass++) {   /* its sides, then each vertex */
        int v = 0;
        for (k = 0; k + 3 <= size && p->display[k] != 0; k += 3 + q * stride) {
            int j;
            q = p->display[k + 1] << 8 | p->display[k + 2];
            for (j = 0; j < q; j++, v++) {
                const u8* e = p->display + k + 3 + j * stride;
                const u8* a = (const u8*) DP(pos->vertex) + (e[at_pos] << 8 | e[at_pos + 1]) * pos->stride;
                const u8* t = tex != NULL ? (const u8*) DP(tex->vertex) + e[at_tex] * tex->stride : NULL;
                const f32 x = mu_ps_be_f32(a);
                const f32 u = t != NULL ? (f32) (s16) (t[0] << 8 | t[1]) : 0.0f;
                if (pass == 0) {
                    if (v == 0 || x < xa) {
                        xa = x;
                        ua = u;
                    }
                    if (v == 0 || x > xb) {
                        xb = x;
                        ub = u;
                    }
                } else {
                    u8* o = out + k + 3 + j * stride;
                    union { f32 f; u32 u; } w;
                    w.f = mu_ps_cut_x(x, how, i);
                    memcpy(xyz + v * 12, a, 12);
                    xyz[v * 12] = (u8) (w.u >> 24);
                    xyz[v * 12 + 1] = (u8) (w.u >> 16);
                    xyz[v * 12 + 2] = (u8) (w.u >> 8);
                    xyz[v * 12 + 3] = (u8) w.u;
                    o[at_pos] = 0;
                    o[at_pos + 1] = (u8) v;
                    if (t != NULL) {
                        const int s = how == MU_PS_CUT_RIGHT && xb > xa ? (int) (ua + (ub - ua) * (w.f - xa) / (xb - xa))
                                                                       : (int) u;
                        memcpy(uv + v * 4, t, 4);
                        uv[v * 4] = (u8) (s >> 8);
                        uv[v * 4 + 1] = (u8) s;
                        o[at_tex] = (u8) v;
                    }
                }
            }
        }
    }
    DISC_SET(mine[pos - p->verts].vertex, xyz);
    mine[pos - p->verts].stride = 12;
    if (tex != NULL) {
        DISC_SET(mine[tex - p->verts].vertex, uv);
        mine[tex - p->verts].stride = 4;
    }
    p->verts = mine;
    p->display = out;
}

/* Joint's drawing number draw, or all from it on (last). */
static void mu_ps_cut_part(int joint, int draw, int last, int how, int i)
{
    HSD_JObj* j = NULL;
    HSD_DObj* d;
    HSD_PObj* p;
    int n = 0;
    lb_80011E24(mnCharSel_804D6CC0, &j, joint, -1);
    for (d = j != NULL ? HSD_JObjGetDObj(j) : NULL; d != NULL; d = d->next, n++) {
        for (p = n == draw || (last && n > draw) ? d->pobj : NULL; p != NULL; p = p->next) {
            mu_ps_cut_mesh(p, how, i);
        }
    }
}

static void mu_ps_cut_doors(void)
{
    int i, k;
    for (i = 0; mu_ps_cut > 0.0f && i < 4; i++) {
        mu_ps_cut_part(0x29 + i, 0, 1, MU_PS_CUT_RIGHT, i);              /* its colour and its border */
        mu_ps_cut_part(0x33 + i, 0, 1, MU_PS_CUT_RIGHT, i);              /* the portrait */
        for (k = 0; k < 4; k++) {
            mu_ps_cut_part((k < 2 ? 0x87 : 0x88) + k + 8 * i, 0, 1, MU_PS_CUT_RIGHT, i);   /* the shutters: 87, 88, 8A, 8B */
        }
        mu_ps_cut_part(0x3D + 6 * i, 0, 1, MU_PS_CUT_HALF, i);           /* the CPU level: its box, words and track */
        mu_ps_cut_part(0x3E + 6 * i, 0, 0, MU_PS_CUT_WORD, i);
        mu_ps_cut_part(0x3E + 6 * i, 1, 0, MU_PS_CUT_WORD, i);
        mu_ps_cut_part(0x3E + 6 * i, 2, 1, MU_PS_CUT_TRACK, i);
        mu_ps_cut_part(0x55, i, 0, MU_PS_CUT_PLATE, i);
    }
}

/* Every frame: the CPU level's knobs on their shorter track, and the part of the portrait that shows. */
static void mu_ps_cut_hold(int i)
{
    const f32 k = mu_ps_track();
    const u8 icon = mnCharSel_803F0DFC.doors[i].sel_icon;
    HSD_JObj* j = NULL;
    HSD_TObj* t;
    f32 look = 0.0f, x;
    int n;
    if (mu_ps_cut <= 0.0f) {
        return;
    }
    lb_80011E24(mnCharSel_804D6CC0, &j, 0x3F + 6 * i, -1);
    if (j != NULL && (HSD_JObjGetTranslationX(j) != -5.0f * k || HSD_JObjGetScaleX(j) != k)) {
        HSD_JObjSetTranslateX(j, -5.0f * k);
        HSD_JObjSetScaleX(j, k);
    }
    for (n = 0; n < 2; n++) {
        j = NULL;
        lb_80011E24(mnCharSel_804D6CC0, &j, 0x40 + 6 * i + n, -1);
        if (j != NULL && HSD_JObjGetScaleX(j) != 1.0f / k) {
            HSD_JObjSetScaleX(j, 1.0f / k);
        }
    }
    if (icon < CSS_NONE) {
        switch (icons[icon].char_kind) {   /* a face at the picture's right, and one at its left */
        case CKind_Donkey: case CKind_Koopa: case CKind_Mars: case CKind_Ness: case CKind_Pikachu: case CKind_PopoNana:
        case CKind_Purin: case CKind_Samus: case CKind_Falco: case CKind_DrMario: case CKind_Emblem: case CKind_Pichu:
            look = 1.0f;
            break;
        case CKind_Ganon:
            look = -1.0f;
            break;
        default:
            break;
        }
    }
    j = NULL;
    lb_80011E24(mnCharSel_804D6CC0, &j, 0x33 + i, -1);
    t = j != NULL && HSD_JObjGetDObj(j) != NULL && HSD_JObjGetDObj(j)->mobj != NULL ? HSD_JObjGetDObj(j)->mobj->tobj : NULL;
    if (t != NULL) {
        x = -(mu_ps_cut / 28.4f) * (1.0f + look) * t->scale.x;
        if (t->translate.x != x) {
            t->translate.x = x;
            t->flags |= TEX_MTX_DIRTY;
        }
    }
}

/* ---- the doors' places ---- */

/* The middle of port i's door. */
static f32 mu_ps_x(int i)
{
    return mu_ps_cut > 0.0f ? mu_ps_left[i] + (14.2f - mu_ps_cut) * 0.5f - 0.04f : MU_PS_X(mu_ps_slot(i));
}

static f32 mu_ps_door_px(int i)   /* in the select's pixels */
{
    return 320.0f + mu_ps_x(i) / MU_CT_PX_X;
}

/* Is a hand's finger (5 right of its place) within port i's door? */
static int mu_ps_on_door(const struct CSSCursorData* c, int i)
{
    const f32 dx = c->xC + 5.0f - mu_ps_x(i), half = 7.1f - mu_ps_cut * 0.5f;
    return dx > -half && dx < half;
}

/* A door's parts, held where the port is whatever their motions do. */
static void mu_ps_hold(int i)
{
    const u8 part[MU_PS_PARTS] = { (u8) (0x29 + i), (u8) (0x2E + i), (u8) (0x33 + i), (u8) (0x3D + 6 * i),
                                   (u8) (0x70 + 5 * i), (u8) (0x73 + 5 * i), (u8) (0x74 + 5 * i),   /* the name list, where it opens, the name */
                                   (u8) (0x85 + 8 * i), (u8) (0xA5 + 2 * i), (u8) (0x38 + i) };
    int k;
    for (k = 0; k < MU_PS_PARTS; k++) {
        HSD_JObj* j = NULL;
        f32 x;
        lb_80011E24(mnCharSel_804D6CC0, &j, part[k], -1);
        if (j == NULL) {
            continue;
        }
        x = k == 3 || k == 6 ? mu_ps_mid[i] : mu_ps_off[i];   /* the slider and the name go with the door's middle */
        if (!mu_ps_based) {
            mu_ps_base[i][k] = HSD_JObjGetTranslationX(j);
        }
        if (HSD_JObjGetTranslationX(j) != mu_ps_base[i][k] + x) {
            HSD_JObjSetTranslateX(j, mu_ps_base[i][k] + x);
        }
    }
    mu_ps_cut_hold(i);
}

static void mu_ps_place(int i)
{
    static const f32 tab[4][4] = { { -35.6f, -28.6f, -26.8f, -21.0f }, { -19.4f, -13.4f, -11.4f, -6.0f },
                                   { -4.2f, 2.2f, 3.5f, 9.4f }, { 11.0f, 17.0f, 19.0f, 24.6f } };
    CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
    const f32 step = !mu_ps_on ? 0.0f : mu_ps_cut > 0.0f ? mu_ps_left[i] - (-30.2f + MU_PS_STEP * (f32) i)
                     : MU_PS_STEP * (f32) (mu_ps_slot(i) - i);
    const int there = mu_rp_on ? mu_rp_there(i)
                      : !mu_ps_on || (mu_ps_usable(i) && (d->p_kind != 3 || d->dooranim_timer != 0));
    const f32 move = (there ? step : MU_PS_AWAY) - mu_ps_off[i];
    const f32 mid = (there ? step - mu_ps_cut * 0.5f : MU_PS_AWAY) - mu_ps_mid[i];
    d->togglebtn_left = tab[i][0] + step;
    d->togglebtn_right = tab[i][1] + step;
    d->teambtn_left = tab[i][2] + step;
    d->teambtn_right = tab[i][3] + step;
    if (!mu_ps_on && !mu_rp_on) {
        return;
    }
    mu_ps_off[i] += move;
    mu_ps_mid[i] += mid;
    mu_ps_hold(i);
    if ((move != 0.0f || mid != 0.0f) && mnCharSel_803F0E8C[i].data != NULL) {
        mnCharSel_803F0E8C[i].data->text->pos_x += mid;
        mnCharSel_803F0E8C[i].data->name_ls->pos_x += move;
    }
    if (mu_ps_cut > 0.0f && mnCharSel_803F0E8C[i].data != NULL) {   /* a long name fits its shorter plate, as in vanilla's */
        mnCharSel_803F0E8C[i].data->text->box_size_x = 160.0f - mu_ps_cut / 0.058f;
    }
}

static void mu_ps_place_all(void)
{
    HSD_JObj* plates = NULL;
    HSD_DObj* p;
    int i, k;
    for (i = 0; i < 4; i++) {
        mu_ps_place(i);
    }
    mu_ps_based = 1;
    lb_80011E24(mnCharSel_804D6CC0, &plates, 0x55, -1);   /* the name plates: one joint's four parts, one a place */
    for (k = 0, p = plates != NULL ? HSD_JObjGetDObj(plates) : NULL; p != NULL && k < 4; k++, p = p->next) {
        int shown = 0;
        for (i = 0; i < 4; i++) {
            shown |= mu_ps_slot(i) == k && mu_ps_off[i] < MU_PS_AWAY * 0.5f;
        }
        if (shown) {
            HSD_DObjClearFlags(p, DOBJ_HIDDEN);
        } else {
            HSD_DObjSetFlags(p, DOBJ_HIDDEN);
        }
    }
}

/* ---- joining, leaving, CPUs ---- */

static void mu_ps_hide_pick(int i)   /* nothing chosen yet: no portrait or name */
{
    mnCharSel_8025D5AC(i, 0, 1);
    mnCharSel_803F0E8C[i].data->text->hidden = 1;
}

/* Port i's coin into the hand of port h, as vanilla's hand takes one. */
static void mu_ps_grab(int h, int i)
{
    struct CSSCursorData* c = mnCharSel_804A0BC0[h];
    struct CSSCharModel* m = mnCharSel_804A0BD0[i];
    m->x5 = (u8) (h + 1);
    c->x5 = 1;
    c->x6 = (u8) i;
    m->x8 = m->x10 = c->xC + 2.7f;
    m->xC = m->x14 = c->x10 - 2.0f;
    mnCharSel_803F0DFC.doors[i].sel_icon = 0xD;
    mnCharSel_803F0DFC.doors[i].sel_icon_prev = 0xD;
    HSD_GObjGXLink_803909D8(m->gobj, c->gobj);
}

/* What hand h carries, put down where it belongs. */
static void mu_ps_let_go(int h)
{
    struct CSSCursorData* c = mnCharSel_804A0BC0[h];
    const int what = c->x6;
    if (c->x5 != 1) {
        return;
    }
    c->x5 = 2;
    if (what < 4) {
        if (mnCharSel_8025FDEC((u8) what) != 0 && what != h) {
            mnCharSel_8025FB50((u8) what, 1);
        } else if (mnCharSel_804D6CB0->vs.start.players[what].ckind == ChKind_None) {
            mnCharSel_804A0BD0[what]->x5 = 0;
            mnCharSel_803F0DFC.doors[what].sel_icon = CSS_NONE;
        }
        mnCharSel_8025DB34((u8) what);
    } else if (what < 8) {
        mnCharSel_803F0DFC.doors[what - 4].is_hold_cpu_slider = 0;
    } else if (what < 12) {
        mnCharSel_803F0DFC.doors[what - 8].is_hold_handicap_slider = 0;
    }
}

/* Nobody holds port i's coin or slider. */
static void mu_ps_freed(int i)
{
    int h;
    for (h = 0; h < 4; h++) {
        struct CSSCursorData* c = mnCharSel_804A0BC0[h];
        if (c->x5 == 1 && c->x6 % 4 == i) {
            c->x5 = 2;
        }
    }
    mnCharSel_803F0DFC.doors[i].is_hold_cpu_slider = 0;
    mnCharSel_803F0DFC.doors[i].is_hold_handicap_slider = 0;
    mnCharSel_804A0BD0[i]->x5 = 0;
}

static void mu_ps_seat(int i, int kind)
{
    CSSDoor* d = &mnCharSel_803F0DFC.doors[i];
    PlayerInitData* p = &mnCharSel_804D6CB0->vs.start.players[i];
    d->p_kind = p->slot_type = (u8) kind;
    p->ckind = ChKind_None;
    p->nametag = 0x78;
    mnCharSel_803F0E8C[i].data->use_tag = 0;
}

static void mu_ps_close(int i)
{
    const int player = mnCharSel_803F0DFC.doors[i].p_kind == 0;
    mu_ps_freed(i);
    if (player) {
        mu_ps_let_go(i);
        if (mnCharSel_803F0E8C[i].data->state != 0) {
            mnCharSel_803F0E8C[i].data->state = 4;
        }
    }
    mu_ps_fresh[i] = 0;
    mu_ps_seat(i, 3);
    mnCharSel_803F0DFC.doors[i].sel_icon = CSS_NONE;
    mnCharSel_803F0DFC.doors[i].sel_icon_prev = CSS_NONE;
    mnCharSel_8025DB34((u8) i);
    if (player && !mu_rp_on) {   /* the door keeps the player's colour while it shuts */
        animateJoint(mnCharSel_804D6CC0, mnCharSel_803F0DFC.doors[i].bg_joint, TOBJ_MASK, (f32) mnCharSel_804D50D8[i]);
    }
}

/* The hand of port i at its door, with the port's coin in it. */
static void mu_ps_deal(int i)
{
    struct CSSCursorData* c = mnCharSel_804A0BC0[i];
    c->xC = mu_ps_x(i) + 1.75f - mu_ps_cut * 0.5f;
    c->x10 = mu_rp_on ? -19.7f : -15.85f;   /* (a room's: under the word) */
    c->xA = 0;
    mu_ps_grab(i, i);
    mu_ps_fresh[i] = 1;
    HSD_JObjClearFlagsAll(GET_JOBJ(c->gobj), JOBJ_HIDDEN);
}

static void mu_ps_join(int i)
{
    mu_ps_freed(i);
    if (mu_ps_max == 2 && i != mnCharSel_804D6CF0) {
        mu_ps_partner = i;
    }
    mnCharSel_803F0DFC.doors[i].p_kind_prev = 3;   /* a CPU's door opens again too */
    mu_ps_seat(i, 0);
    mu_ps_deal(i);
    mu_ps_new[i] = 1;
    mnCharSel_8025DB34((u8) i);
    mu_ps_hide_pick(i);
    sfxForward();
}

static void mu_ps_add_cpu(int i, struct CSSCursorData* c)
{
    mu_ps_freed(i);
    mnCharSel_803F0DFC.doors[i].p_kind_prev = 3;
    mu_ps_seat(i, 1);
    c->xC = mu_ps_x(i);
    c->x10 = 2.5f;
    mu_ps_grab(c->x4, i);
    mnCharSel_8025DB34((u8) i);
    mu_ps_hide_pick(i);
    lbAudioAx_800237A8(0xB7, 0x7F, 0x40);
}

static int mu_ps_room_for_cpu(void)
{
    int n = 0, i;
    if (mu_rp_on && !mu_rp_owner()) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        n += mnCharSel_803F0DFC.doors[i].p_kind == 1;
    }
    return n < mu_ps_cpus;
}

/* The free port whose sign this hand is on, or -1. */
static int mu_ps_over(const struct CSSCursorData* c)
{
    int i;
    if (c->x5 == 1 || c->x5 == 3 || c->x10 >= 0.2f || mnCharSel_803F0E8C[c->x4].data->state != 0) {
        return -1;
    }
    for (i = 0; i < 4; i++) {
        if (mu_ps_free(i) && mu_ps_on_door(c, i)) {
            return i;
        }
    }
    return -1;
}

static void mu_ps_rest(struct CSSCursorData* c, HSD_JObj* jobj)
{
    mu_ps_let_go(c->x4);
    if (mnCharSel_803F0E8C[c->x4].data->state != 0) {
        mnCharSel_803F0E8C[c->x4].data->state = 4;
    }
    c->x5 = 3;
    c->xA = 0;
    HSD_JObjSetFlagsAll(jobj, JOBJ_HIDDEN);
}

/* Before vanilla's hand: 1 when this frame of it is done. */
static int mu_ps_cursor(struct CSSCursorData* c, HSD_JObj* jobj)
{
    const int i = c->x4;
    const u32 trigger = HSD_PadCopyStatus[i].trigger;
    int k;
    if (mu_rp_on) {
        return mu_rp_cursor(c, jobj);
    }
    if (!mu_ps_on) {
        return 0;
    }
    if (mu_ps_room()) {
        return mu_ps_room_cursor(c, jobj);
    }
    if (HSD_PadCopyStatus[i].err != 0) {   /* unplugged: the port is free again; the event's opener's waits */
        if (mnCharSel_803F0DFC.doors[i].p_kind == 0 && i != mnCharSel_804D6CF0) {
            mu_ps_close(i);
        }
        if (c->x5 != 3) {
            mu_ps_rest(c, jobj);
        }
        return 1;
    }
    if (mnCharSel_803F0DFC.doors[i].p_kind != 0) {
        const int partner_free = mu_ps_max == 2 && mnCharSel_803F0DFC.doors[mu_ps_partner].p_kind != 0;
        if ((trigger & HSD_PAD_START) && (mu_ps_usable(i) || partner_free)) {
            if (mu_ps_max == 2 && i != mu_ps_partner && mnCharSel_803F0DFC.doors[mu_ps_partner].p_kind == 1) {
                mu_ps_close(mu_ps_partner);
            }
            mu_ps_join(i);
        } else {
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
    if ((trigger & HSD_PAD_B) && c->x5 == 1 && c->x6 < 4) {
        if (c->x6 == i && i != mnCharSel_804D6CF0) {   /* the coin in hand: out */
            mu_ps_close(i);
            mu_ps_rest(c, jobj);
            sfxBack();
            return 1;
        }
        if (c->x6 != i && mnCharSel_804D6CB0->vs.start.players[c->x6].ckind == ChKind_None) {   /* a CPU not placed yet */
            mu_ps_close(c->x6);
            sfxBack();
            return 1;
        }
    }
    k = (trigger & HSD_PAD_A) && (mu_ps_net || mu_ps_room_for_cpu()) ? mu_ps_over(c) : -1;
    if (k >= 0 && mu_ps_net) {
        mu_iw_press(c, k);
        return 1;
    }
    if (k >= 0) {
        mu_ps_add_cpu(k, c);
        return 1;
    }
    return 0;
}

/* The hand still holds its coin where the door opened: vanilla would put it away below the icons. */
static int mu_ps_carried(const struct CSSCursorData* c)
{
    return (mu_ps_on || mu_rp_on) && mu_ps_fresh[c->x4] && c->x6 == c->x4;
}

/* A on a door's tab: a CPU's or the player's own door closes. */
static int mu_ps_tab(int door, const struct CSSCursorData* c)
{
    const int kind = mnCharSel_803F0DFC.doors[door].p_kind;
    if (!mu_ps_on) {
        return 0;
    }
    if (mu_ps_room() && kind != 1) {
        return 0;   /* a room's door: its player's, as in any room */
    }
    if (kind == 1) {
        if (mu_ps_room() && mu_lobby.phase == 1) {
            lbAudioAx_80024030(3);
            return 1;
        }
        mu_ps_close(door);
        sfxMove();
    } else if (kind == 0 && door == c->x4 && door != mnCharSel_804D6CF0) {
        mu_ps_close(door);
        sfxBack();
    } else if (kind == 0) {
        lbAudioAx_80024030(3);
    }
    return 1;
}

static int mu_ps_joining(int i)
{
    return (mu_ps_on || mu_rp_on) && mu_ps_new[i];
}

/* ---- every frame, after the doors' own ---- */

static u8 mu_ps_lit(f32 v)
{
    return (u8) (v >= 1.0f ? 255.0f : v <= 0.0f ? 0.0f : v * 255.0f);
}

/* A word turns over to the next, half its frames each; from none it only turns in. */
static void mu_ps_sign_turn(MuPsSign* s, int want)
{
    if (s->turn != 0) {
        if (++s->turn == MU_PS_TURN / 2 + 1) {
            s->from = s->word;
            s->word = s->next;
        }
        if (s->turn > MU_PS_TURN) {
            s->turn = 0;
        }
    } else if (want != s->word) {
        s->next = (u8) want;
        s->turn = 1;
        if (s->word == MU_PS_NONE) {
            s->turn = MU_PS_TURN / 2;
            s->from = MU_PS_NONE;
        }
    }
}

static void mu_ps_sign_set(MuPsSign* s, int word)   /* at once */
{
    s->word = s->next = s->from = (u8) word;
    s->turn = 0;
}

static f32 mu_ps_sign_flip(const MuPsSign* s)
{
    const f32 v = s->turn != 0 ? cosf(3.14159265f * (f32) s->turn / (f32) MU_PS_TURN) : 1.0f, a = v < 0.0f ? -v : v;
    return a < 0.02f ? 0.02f : a;
}

/* What the ring says round that word. */
static int mu_ps_ring_says(int word, const MuPsLook* k)
{
    if (word == MU_PS_ICON) {
        return MU_PS_INVITE;
    }
    if (word == MU_PS_NONE) {
        return k->go == 1 ? (k->cpu ? MU_PS_CPU : MU_PS_JOINED) : k->cpu ? MU_PS_ADD : MU_PS_INVITE;
    }
    return word;
}

static void mu_ps_sign_hide(MuPsSign* s)
{
    if (s->sign != NULL && s->ring != NULL) {
        HSD_JObjSetFlagsAll(s->sign, JOBJ_HIDDEN);
        HSD_JObjSetFlagsAll(s->ring, JOBJ_HIDDEN);
    }
}

static void mu_ps_sign_draw(int i, const MuPsLook* look)
{
    MuPsSign* s = &mu_ps_sign[i];
    const f32 lit = 1.0f + 0.3f * s->glow, flip = mu_ps_sign_flip(s), x = mu_ps_x(i);
    const int half = s->turn != 0 && s->turn <= MU_PS_TURN / 2;
    const int now = mu_ps_ring_says(half ? s->next : s->word, look);
    const int old = s->turn != 0 ? mu_ps_ring_says(half ? s->word : s->from, look) : now;
    const f32 u = (f32) s->turn / (f32) MU_PS_TURN;
    /* the ring's own colour: a little of the port's, more of it as it stands up to be the door's frame */
    const f32* c = look->go != 0 && look->cpu ? mu_ps_grey : mu_ps_colour[i];
    const f32 deep = 0.28f + (look->go != 0 ? 0.06f * (f32) (int) (10.0f * look->stand + 0.5f) : 0.0f);
    HSD_JObj* j;
    HSD_MObj* m;
    int k;
    if (s->sign == NULL || s->ring == NULL) {
        return;
    }
    s->spin += s->rate * (3.14159265f / 300.0f);
    if (s->spin > 6.2831853f) {
        s->spin -= 6.2831853f;
    }
    HSD_JObjClearFlagsAll(s->sign, JOBJ_HIDDEN);
    HSD_JObjClearFlagsAll(s->ring, JOBJ_HIDDEN);
    mu_ps_hide_joint(s->sign, 1);   /* Get ready! */
    mu_ps_hide_joint(s->ring, 1);
    mu_ps_hide_joint(s->ring, 4);
    if (mu_ps_clock % 600 == 0) {
        HSD_JObjReqAnimAll(s->sign, 0.0f);
        HSD_JObjReqAnimAll(s->ring, 0.0f);
    }
    HSD_JObjAnimAll(s->sign);
    HSD_JObjAnimAll(s->ring);

    /* the word's own material pulses from .3 to .6 in green and blue: how far, put into this colour */
    m = mu_ps_mobj(s->sign, 4);
    if (s->word >= MU_PS_WORDS) {
        mu_ps_hide_joint(s->sign, 4);
    } else if (m != NULL) {
        const f32* w = s->word == MU_PS_ADD || s->word == MU_PS_CPU ? mu_ps_grey : mu_ps_colour[i];
        const f32 pulse = ((f32) m->mat->diffuse.b / 255.0f - 0.3f) / 0.7f;
        const f32 big = look->go != 0 && s->word != MU_PS_PRESS ? 1.18f : 1.0f;
        m->mat->diffuse.r = mu_ps_lit((w[0] + (1.0f - w[0]) * pulse) * lit);
        m->mat->diffuse.g = mu_ps_lit((w[1] + (1.0f - w[1]) * pulse) * lit);
        /* (blue last: the animation writes all three again next frame) */
        m->mat->diffuse.b = mu_ps_lit((w[2] + (1.0f - w[2]) * pulse) * lit);
        if (mu_ps_words_ok && m->tobj != NULL) {
            m->tobj->imagedesc = s->word != MU_PS_PRESS ? &mu_ps_word_desc[s->word] : mu_ps_press_desc;
        }
        j = NULL;
        lb_80011E24(s->sign, &j, 4, -1);
        HSD_JObjSetScaleX(j, big);
        HSD_JObjSetScaleY(j, big * flip);
    }
    for (k = 0; k < 2; k++) {   /* one ring's words fade to the next's */
        HSD_JObj* root = k == 0 ? s->sign : s->ring;
        const int says = k == 0 ? now : old;
        const f32 a = look->alpha * (old == now ? (k == 0 ? 1.0f : 0.0f) : k == 0 ? u : 1.0f - u);
        const f32 b = lit * look->dim, q = look->red;
        HSD_JObjSetTranslateX(root, x);
        m = mu_ps_mobj(root, 3);
        if (m == NULL) {
            continue;
        }
        if (a <= 0.0f || (!mu_ps_words_ok && k == 1)) {
            mu_ps_hide_joint(root, 3);
            continue;
        }
        m->mat->diffuse.r = mu_ps_lit((1.0f - deep + deep * c[0]) * b * (1.0f + 0.25f * q));
        m->mat->diffuse.g = mu_ps_lit((1.0f - deep + deep * c[1]) * b * (1.0f - 0.65f * q));
        m->mat->diffuse.b = mu_ps_lit((1.0f - deep + deep * c[2]) * b * (1.0f - 0.7f * q));
        if (mu_ps_words_ok) {
            HSD_MObjSetAlpha(m, mu_ps_ring_alpha * a);
            if (m->tobj != NULL) {
                m->tobj->imagedesc = says != MU_PS_PRESS ? &mu_ps_ring_desc[says] : mu_ps_press_ring;
            }
        }
        j = NULL;
        lb_80011E24(root, &j, 2, -1);
        if (j != NULL) {
            HSD_JObjSetRotationX(j, -1.047198f * (1.0f - look->stand));
            HSD_JObjSetScaleX(j, look->size);
            HSD_JObjSetScaleY(j, look->size);
            HSD_JObjSetScaleZ(j, look->size);
        }
        j = NULL;
        lb_80011E24(root, &j, 3, -1);
        HSD_JObjSetRotationZ(j, s->spin);
    }
}

/* This PC has a controller nobody plays with, which could take port i with START. Offline an event's ports are the
 * sockets (with two players any of them takes the second port); in a room the host counts them. */
static int mu_ps_can_start(int i)
{
    int k;
    if (mu_ps_room()) {
        return mu_lobby.spare != 0;
    }
    if (mu_ps_max != 2) {
        return HSD_PadCopyStatus[i].err == 0;
    }
    for (k = 0; k < 4; k++) {
        if (k != mnCharSel_804D6CF0 && HSD_PadCopyStatus[k].err == 0 && mnCharSel_803F0DFC.doors[k].p_kind != 0) {
            return 1;
        }
    }
    return 0;
}

/* What a free port says: PRESS START, while a controller is there for it, taking turns with INVITE or ADD CPU; both of
 * those with a hand on it; PRESS START for whoever is choosing it. */
static int mu_ps_says(int i, int over, u32 clock)
{
    const int cpu = mu_ps_room_for_cpu(), can = mu_ps_can_start(i);
    const int other = mu_ps_net ? (over && cpu ? MU_PS_BOTH : MU_PS_INVITE) : cpu ? MU_PS_ADD : MU_PS_NONE;
    if (!mu_ps_words_ok || mu_cp_on(i)) {
        return MU_PS_PRESS;
    }
    if (other == MU_PS_NONE) {
        return can ? MU_PS_PRESS : MU_PS_NONE;
    }
    return !over && can && clock < MU_PS_HOLD_PRESS ? MU_PS_PRESS : other;
}

static void mu_ps_sign_frame(int i, int over, u32 clock)
{
    static const MuPsLook rest = { 0, 0, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f };
    MuPsSign* s = &mu_ps_sign[i];
    const int want = mu_ps_says(i, over, clock);
    if (!mu_ps_free(i) || want == MU_PS_NONE) {   /* (nothing to do with it: no CPUs, nobody to ask, no controller) */
        mu_ps_sign_set(s, want);
        s->glow = 0.0f;
        s->rate = 1.0f;
        mu_ps_sign_hide(s);
        return;
    }
    mu_ps_sign_turn(s, want);
    s->glow += ((over ? 0.5f + 0.5f * sinf((f32) mu_ps_clock / 8.0f) : 0.0f) - s->glow) * 0.25f;
    mu_ps_sign_draw(i, &rest);
}

static void mu_ps_frame(HSD_GObj* gobj)
{
    const u32 clock = mu_ps_clock % (MU_PS_HOLD_PRESS + MU_PS_HOLD_OTHER);   /* every sign together */
    int over[4] = { 0, 0, 0, 0 };
    int i;
    (void) gobj;
    if (!mu_ps_on || mnCharSel_804D6CF6 == 5) {
        return;
    }
    for (i = 0; i < 4; i++) {
        const int k = mu_ps_over(mnCharSel_804A0BC0[i]);
        if (k >= 0) {
            over[k] = 1;
        }
        mu_ps_new[i] = 0;
    }
    mu_ps_place_all();
    for (i = 0; i < 4; i++) {
        mu_ps_sign_frame(i, over[i], clock);
    }
    mu_ps_clock++;
}

/* ---- the select's start ---- */

/* Before the select's own model: which ports there are, and the one-player screen without its door. */
static void mu_ps_make_screen(void)
{
    PlayerInitData* p = mnCharSel_804D6CB0->vs.start.players;
    HSD_GObj* gobj;
    int i;
    mu_ps_on = (u8) mu_tmce_ev_css_group();
    mu_ps_cut = mu_ps_on ? mu_tmce_ev_css_cut() : 0.0f;
    mu_ps_top = NULL;
    mu_rp_on = 0;   /* (a room's own: mu_rp_make) */
    mu_ps_based = 0;
    memset(mu_ps_sign, 0, sizeof mu_ps_sign);
    for (i = 0; i < 4; i++) {
        mu_ps_off[i] = mu_ps_mid[i] = 0.0f;
        mu_ps_fresh[i] = mu_ps_new[i] = 0;
    }
    if (!mu_ps_on) {
        for (i = 0; i < 4; i++) {
            mu_ps_place(i);   /* the tabs' own places again */
        }
        return;
    }
    if (mnCharSel_804D6CF0 < 0 || mnCharSel_804D6CF0 > 3) {
        mnCharSel_804D6CF0 = 0;
    }
    mu_ps_cpus = 0;
    mu_ps_max = mu_tmce_ev_css_ports(&mu_ps_cpus);
    mu_ps_partner = mnCharSel_804D6CF0 == 0 ? 1 : 0;
    for (i = 0; mu_ps_max == 2 && i < 4; i++) {
        if (i != mnCharSel_804D6CF0 && p[i].slot_type != 3) {
            mu_ps_partner = i;
            break;
        }
    }
    mu_ps_room_screen(p);   /* a lobby room's: its ports */
    for (i = 0; i < 4 && !mu_lobby_event_select(); i++) {
        const int kind = p[i].slot_type;
        if (i == mnCharSel_804D6CF0) {
            p[i].slot_type = 0;
        } else if (!mu_ps_usable(i) || (kind == 0 && HSD_PadCopyStatus[i].err != 0) || (kind == 1 && !mu_ps_cpus) || kind > 1) {
            p[i].slot_type = 3;
            p[i].ckind = ChKind_None;
        }
    }

    gobj = GObj_Create(4, 5, 0x80);
    mu_ps_top = HSD_JObjLoadJoint(DP(css_models->regend_menu.joint));
    HSD_JObjAddAnimAll(mu_ps_top, DP(css_models->regend_menu.animjoint), DP(css_models->regend_menu.matanim_joint),
                       DP(css_models->regend_menu.shapeanim_joint));
    HSD_GObjObject_80390A70(gobj, HSD_GObj_JObjKind, mu_ps_top);
    GObj_SetupGXLink(gobj, HSD_GObj_JObjCallback, 1, 0x80);
    HSD_JObjReqAnimAll(mu_ps_top, 0.0f);
    HSD_JObjAnimAll(mu_ps_top);
    animateJoint(mu_ps_top, 0x24, TOBJ_MASK, mnCharSel_803F0A48.mode_info[0xE].mode_ffa_frame);
    HSD_JObjSetFlagsAll(mu_ps_top, JOBJ_HIDDEN);   /* the icons are VS mode's (they flash when chosen); the door goes */
    for (i = 1; i < 0x28; i = i == 1 ? 0x24 : i + 1) {
        HSD_JObj* j = NULL;
        lb_80011E24(mu_ps_top, &j, i, -1);
        if (j != NULL) {
            HSD_JObjClearFlags(j, JOBJ_HIDDEN);
        }
    }
}

static HSD_JObj* mu_ps_load_sign(const DynamicModelDesc* md)
{
    HSD_GObj* gobj = GObj_Create(4, 5, 0x80);
    HSD_JObj* j = HSD_JObjLoadJoint(DP(md->joint));
    HSD_MatAnimJointSlot* mat = DP(md->matanims);
    HSD_AnimJointSlot* an = DP(md->anims);
    HSD_JObjAddAnimAll(j, an != NULL ? DP(an[0]) : NULL, mat != NULL ? DP(mat[0]) : NULL, NULL);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_JObjKind, j);
    GObj_SetupGXLink(gobj, HSD_GObj_JObjCallback, 1, 0x81);
    HSD_JObjReqAnimAll(j, 0.0f);
    HSD_JObjAnimAll(j);
    HSD_JObjSetTranslateY(j, MU_PS_Y + 11.0f * MU_PS_SY);
    HSD_JObjSetTranslateZ(j, 0.2f);
    HSD_JObjSetScaleX(j, MU_PS_SX);
    HSD_JObjSetScaleY(j, MU_PS_SY);
    HSD_JObjSetScaleZ(j, MU_PS_SX);
    HSD_JObjSetFlagsAll(j, JOBJ_HIDDEN);
    return j;
}

/* Tournament mode's sign, for each port, hidden. */
static void mu_ps_load_signs(void)
{
    SceneDesc* scene = NULL;
    const DynamicModelDesc* md = NULL;
    int i;
    if (mu_ps_archive == NULL) {
        mu_ps_archive = lbArchive_LoadArchive(lbLang_IsSavedLanguageJP() ? "GmTou4p.dat" : "GmTou4p.usd");
        mu_ps_words_ok = 0;
    }
    if (mu_ps_archive != NULL) {
        scene = HSD_ArchiveGetPublicAddress(mu_ps_archive, "ScGamTour_scene_data");
    }
    if (scene != NULL && DP(scene->models) != NULL) {
        md = DP(DP(scene->models)[8]);
    }
    for (i = 0; md != NULL && i < 4; i++) {
        mu_ps_sign[i].sign = mu_ps_load_sign(md);
        mu_ps_sign[i].ring = mu_ps_load_sign(md);
        mu_ps_pictures(mu_ps_sign[i].sign);
        mu_ps_sign[i].rate = 1.0f;
    }
}

/* Once the select's model is there, before its texts are. */
static void mu_ps_make(void)
{
    static const u8 gone[5] = { 1, 0x24, 0x25, 0x26, 0x27 };
    HSD_GObj* gobj;
    int i;
    if (!mu_ps_on) {
        return;
    }
    mu_ps_cut_doors();
    for (i = 0; i < 5; i++) {
        mu_ps_hide_joint(mnCharSel_804D6CC0, gone[i]);
    }
    for (i = 0; i < 4; i++) {
        mnCharSel_803F0DFC.doors[i].p_kind = mnCharSel_804D6CB0->vs.start.players[i].slot_type;
        mnCharSel_803F0DFC.doors[i].dooranim_timer = 0;
    }
    mu_ps_load_signs();
    mu_ps_clock = 0;
    mu_iw_load();
    gobj = GObj_Create(4, 5, 0x80);
    HSD_GObj_SetupProc(gobj, mu_ps_frame, 5);
}

/* Once the hands are there: a free port's stays away, the others' stand by their doors. */
static void mu_ps_hands(void)
{
    int i;
    if (mu_ps_on) {
        mu_ps_place_all();   /* now that the texts have taken their places from the doors */
    }
    for (i = 0; mu_ps_on && i < 4; i++) {
        struct CSSCursorData* c = mnCharSel_804A0BC0[i];
        if (mnCharSel_803F0DFC.doors[i].p_kind == 0 && HSD_PadCopyStatus[i].err == 0) {
            c->xC += mu_ps_off[i];
        } else {
            c->x5 = 3;
            HSD_JObjSetFlagsAll(GET_JOBJ(c->gobj), JOBJ_HIDDEN);
        }
    }
}

static void mu_ps_free_all(void)
{
    if (mu_ps_archive != NULL) {
        lbArchive_80016EFC(mu_ps_archive);
        mu_ps_archive = NULL;
    }
    mu_ps_words_ok = 0;
    mu_ps_on = mu_rp_on = 0;
    mu_ps_cut = 0.0f;
    memset(mu_ps_off, 0, sizeof mu_ps_off);
    memset(mu_ps_mid, 0, sizeof mu_ps_mid);
}

#include "mu_event_select.inc"
#include "mu_room_ports.inc"
