/* The screens of the contest of single-player modes (docs/stadium-mode-2026-12-22.md): the host's menu and its windows,
 * the vote or the wheel for an event, one fighter for everyone and their costumes, whose turn it is, the standings, the
 * champion. Their look is the mockup agreed with the user, tools/melee_mockup/examples/stadium/mockup.js: its places and
 * times are this file's. One scene: a page follows a page with nothing to load between them.
 *
 * Everyone here has a controller of their own, and each page reads those it is for: the host's menu the host's, a vote
 * everyone's, a turn its player's. SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/inlines.h>
#include <mu_native.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/random.h>
#include "mu_contest_kit.h"
#include "mu_contest_net.h"
#include "mu_contest_screens.h"

float cosf(float);
float sinf(float);
float sqrtf(float);

#define N MU_CONTEST_PLAYERS
#define PLACES MU_CONTEST_STAGES

/* What each event asks, and how its count reads: one, more than one. */
static const struct { const char *says, *one, *more; } about[MU_CE_EVENTS] = {
    [MU_CE_HOME_RUN] = { "Send Sandbag as far as you can.", "ft", "ft" },
    [MU_CE_TARGETS] = { "Break all ten as fast as you can.", "target", "targets" },
    [MU_CE_10MAN] = { "Knock out ten as fast as you can.", "KO", "KOs" },
    [MU_CE_100MAN] = { "Knock out a hundred as fast as you can.", "KO", "KOs" },
    [MU_CE_3MIN] = { "The most KOs in three minutes.", "KO", "KOs" },
    [MU_CE_15MIN] = { "The most KOs in fifteen minutes.", "KO", "KOs" },
    [MU_CE_ENDLESS] = { "The most KOs before you are knocked out.", "KO", "KOs" },
    [MU_CE_CRUEL] = { "The most KOs before you are knocked out.", "KO", "KOs" },
    [MU_CE_EGGS] = { "Break the most eggs in a minute.", "egg", "eggs" },
    [MU_CE_SLALOM] = { "Round the most poles in a minute.", "pole", "poles" },
    [MU_CE_SHINED_BLIND] = { "The most shines in ten seconds.", "shine", "shines" },
    [MU_CE_REACTION] = { "The quickest average of five shines.", "frames", "frames" },
    [MU_CE_UNDER_FIRE] = { "Stall on the ledge while the lava rises.", "s", "s" },
    [MU_CE_LCANCEL] = { "The most L-cancels in a minute.", "L-cancel", "L-cancels" },
    [MU_CE_LEDGEDASH] = { "The most clean ledgedashes in a minute.", "ledgedash", "ledgedashes" },
    [MU_CE_WAVEDASH] = { "The most clean wavedashes in a minute.", "wavedash", "wavedashes" },
    [MU_CE_COMBO] = { "The longest combo in a minute.", "hit", "hits" },
    [MU_CE_SDI] = { "The most escapes in a row in a minute.", "escape", "escapes" },
    [MU_CE_LEDGETECH] = { "The most ledgetechs in a row in a minute.", "ledgetech", "ledgetechs" },
    [MU_CE_TECH_COUNTER] = { "The most ledgetechs of Marth's counter in a minute.", "ledgetech", "ledgetechs" },
    [MU_CE_LASER_LAND] = { "The most laser landings in a minute.", "landing", "landings" },
    [MU_CE_PHILLIP] = { "Beat him with as many stocks left as you can.", "stock", "stocks" },
    [MU_CE_FREE_FOR_ALL] = { "Everyone at once: 4 stocks, 8 minutes.", "stock", "stocks" },
    [MU_CE_DOUBLES] = { "Two against two: 4 stocks, 8 minutes.", "stock", "stocks" },
    [MU_CE_WAR] = { "Take a stock and it is yours: 2 stocks, 4 minutes.", "stock", "stocks" },
    [MU_CE_TAG] = { "Don't be it when time runs out: 3 stocks, 8 minutes.", "stock", "stocks" },
    [MU_CE_KNOCKBACK] = { "Moves launch at random angles: 4 stocks, 8 minutes.", "stock", "stocks" },
    [MU_CE_TENNIS] = { "The last one standing takes the point. One game.", "point", "points" },
    [MU_CE_VOLLEYBALL] = { "One set, to 11 points.", "point", "points" },
    [MU_CE_SMASHKETBALL] = { "Knock the ball through their hoop. First to 5 goals.", "goal", "goals" },
    [MU_CE_SOCCER] = { "Knock the ball over their goal line. First to 5 goals.", "goal", "goals" },
};

static const char* const place_name[PLACES] = {
    "Dr. Mario", "Mario", "Luigi", "Bowser", "Peach", "Yoshi", "Donkey Kong", "Captain Falcon", "Ganondorf",
    "Falco", "Fox", "Ness", "Ice Climbers", "Kirby", "Samus", "Zelda", "Link", "Young Link",
    "Pichu", "Pikachu", "Jigglypuff", "Mewtwo", "Mr. Game & Watch", "Marth", "Roy",
};

/* The stage select's places, and its rows of them. */
static const char* const arena_name[MU_CONTEST_ARENAS] = {
    "Princess Peach's Castle", "Rainbow Cruise", "Kongo Jungle", "Jungle Japes", "Great Bay", "Temple",
    "Yoshi's Story", "Yoshi's Island", "Fountain of Dreams", "Green Greens", "Corneria", "Venom",
    "Brinstar", "Brinstar Depths", "Onett", "Fourside", "Mute City", "Big Blue",
    "Pokemon Stadium, frozen", "Poke Floats", "Mushroom Kingdom", "Mushroom Kingdom II", "Icicle Mountain", "Flat Zone",
    "Battlefield", "Final Destination", "Dream Land N64", "Yoshi's Island N64", "Kongo Jungle N64",
};
enum { ARENA_ROWS = 5 };
static const s8 arena_row[ARENA_ROWS][8] = {
    { 22, 0, 2, 4, 6, 8, 10, 23 }, { 1, 3, 5, 7, 9, 11, -1, -1 }, { 12, 14, 16, 18, 20, -1, -1, -1 },
    { 13, 15, 17, 19, 21, -1, -1, -1 }, { 24, 25, 26, 27, 28, -1, -1, -1 },
};

enum { ROW_PICK, ROW_LENGTH, ROW_TRIES, ROW_ORDER, ROW_SAME, ROW_DOUBLES, ROW_EVENTS, ROWS };
enum { W_NONE, W_EVENTS, W_STAGES, W_FIGHTERS, W_PRESETS, W_ARENAS };
enum { VOTE_TIME = 600, FIGHTER_TIME = 1200, COSTUME_TIME = 900, READY_TIME = 1800 };
enum { WHEEL_OPEN = 16, WHEEL_STOP = 270, WHEEL_AFTER = 110 };
static const u8 lengths[5] = { 3, 5, 7, 10, 0 };

static struct {
    int page, t;
    int row;                          /* the host's menu */
    int window, age, back_age;
    int col, line;                    /* the Events window's cursor */
    struct { MuCtPreset is[32]; u8 at[3][32]; int n[3], col, line; } his;   /* Phillip's presets, in the window's columns */
    int spot[N];                      /* each player's place in the 25 */
    int arena;                        /* the host's, among Phillip's stages */
    int wish[N], same;                /* the fighter's vote: what each wants, and what it came to */
    int ready[N], settled;
    int at[N], votes[N], cast[N], casts, pick, over;   /* the event's vote */
    struct { const char* name; int can; } wheel[MU_CE_EVENTS > PLACES ? MU_CE_EVENTS : PLACES];
    int fighters;                     /* the wheel has them, not the events */
    int wheel_n, wheel_to, wheel_rows, wheel_seen;
    char hold[4];                     /* controllers: the direction held, and for how long */
    u8 held[4];
    int waits;                        /* a turn's: Phillip's AIs aren't all here yet */
    int leaving, no_parts;
    int walk;                         /* on the stage everyone moves about on: any other page is another scene */
    int shown;                        /* the host's menu is up, with their settings */
} S;

static char line_[96];

/* ---- who is here ---- */

static int here(int* who)
{
    int i, n = 0;
    for (i = 0; i < N; i++) {
        if (mu_ct_player[i].kind == 1) {
            who[n++] = i;
        }
    }
    return n;
}

static int host(void)
{
    int who[N];
    const int of = mu_contest_net_host();
    if (of >= 0 && mu_ct_player[of].kind == 1) {
        return of;
    }
    return here(who) > 0 ? who[0] : 0;
}

/* Everyone but the host, who is at the menu, moves about while it is set up; the wheel has them all. */
static int on_stage(int* who, int wheel)
{
    int i, n = 0;
    for (i = 0; i < N; i++) {
        if (mu_contest_stage_has(i, wheel)) {
            who[n++] = i;
        }
    }
    return n;
}

int mu_contest_stage_has(int slot, int wheel) { return mu_ct_player[slot].kind == 1 && (wheel || slot != host()); }

static const char* name_of(int i)
{
    static const char* const ports[N] = { "P1", "P2", "P3", "P4" };
    return mu_ct_player[i].name[0] != 0 ? mu_ct_player[i].name : ports[i];
}

static int fast_only(void)
{
    int who[N], i;
    const int n = here(who);
    for (i = 0; i < n; i++) {
        const int c = mu_ct_player[who[i]].character;
        if (c != CKind_Fox && c != CKind_Falco) {
            return 0;
        }
    }
    return 1;
}

/* ---- what can come up ---- */

static unsigned int open_events(void)   /* while the host sets it up, one fighter for everyone may still be Fox */
{
    int who[N];
    return mu_contest_open(&mu_ct_set, mu_ct_set.same != MU_CONTEST_OWN || fast_only(), here(who));
}

static int fits(int event)
{
    if (event == MU_CE_PHILLIP) {
        return mu_ct_set.preset_count > 0;
    }
    if (mu_contest_together(event)) {
        int who[N];
        return mu_contest_enough(event, here(who)) && !(mu_ct_set.no_court >> event & 1);
    }
    return !mu_contest_fox_falco_only(event) || mu_ct_set.same != MU_CONTEST_OWN || fast_only();
}

static int rounds(void)
{
    const int open = mu_contest_count_bits(open_events());
    return mu_ct_set.length > 0 && mu_ct_set.length < open ? mu_ct_set.length : open;
}

static int could(int place)   /* something that is on can be played with this fighter */
{
    int who[N];
    return mu_contest_open(&mu_ct_set, 0, here(who)) != 0 || (MU_CONTEST_FAST >> place & 1);
}

static int drawable(void)
{
    int i;
    for (i = 0; mu_ct_set.same == MU_CONTEST_SAME_RANDOM && i < PLACES; i++) {
        if ((mu_ct_set.fighters >> i & 1) && could(i)) {
            return 1;
        }
    }
    return mu_ct_set.same != MU_CONTEST_SAME_RANDOM;
}

/* ---- the controllers ---- */

enum { K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8, K_A = 16, K_B = 32, K_X = 64, K_START = 128, K_Y = 256 };

static int keys[N];   /* this frame's, by player */

static void read_keys(void)
{
    int pad, i, got[4];
    for (pad = 0; pad < 4; pad++) {
        const HSD_PadStatus* p = &HSD_PadCopyStatus[pad];
        const u32 b = p->button, now = p->trigger;
        const int dir = (b & HSD_PAD_DPADUP) || p->nml_stickY > 0.6f     ? K_UP
                        : (b & HSD_PAD_DPADDOWN) || p->nml_stickY < -0.6f  ? K_DOWN
                        : (b & HSD_PAD_DPADLEFT) || p->nml_stickX < -0.6f  ? K_LEFT
                        : (b & HSD_PAD_DPADRIGHT) || p->nml_stickX > 0.6f  ? K_RIGHT : 0;
        got[pad] = 0;
        if (dir != S.hold[pad]) {
            S.hold[pad] = (char) dir;
            S.held[pad] = 0;
        }
        if (dir != 0) {
            if (S.held[pad] == 0 || (S.held[pad] >= 18 && (S.held[pad] - 18) % 5 == 0)) {
                got[pad] = dir;
            }
            S.held[pad] = S.held[pad] >= 198 ? 194 : S.held[pad] + 1;
        }
        got[pad] |= (now & HSD_PAD_A ? K_A : 0) | (now & HSD_PAD_B ? K_B : 0) | (now & HSD_PAD_X ? K_X : 0) |
                    (now & HSD_PAD_Y ? K_Y : 0) |
                    (now & HSD_PAD_START ? K_START : 0);
    }
    for (i = 0; i < N; i++) {
        keys[i] = mu_ct_player[i].kind == 1 ? got[mu_ct_player[i].port & 3] : 0;
    }
}

static int anyone(int what)
{
    return (keys[0] | keys[1] | keys[2] | keys[3]) & what;
}

static void sfx_no(void) { lbAudioAx_80024030(3); }

/* ---- pages ---- */

static void wheel_make(void);
static void presets_list(void);

/* Any fighter's presets, the pros', the levels'. */
static void presets_list(void)
{
    int i;
    memset(&S.his, 0, sizeof S.his);
    for (i = 0; i < mu_ct_set.preset_count; i++) {
        int c;
        mu_contest_preset(i, &S.his.is[i]);
        c = S.his.is[i].kind == MU_CT_PRO ? 1 : S.his.is[i].kind == MU_CT_LEVEL ? 2 : 0;
        S.his.at[c][S.his.n[c]++] = (u8) i;
    }
}

/* To the stage and back: another state of the mode. */
static void change(int page, int state)
{
    mu_ct_page = page;
    S.leaving = 1;
    gm_SetNextGameModeStateId(state);
    gm_801A4B60();
}

static void go(int page)
{
    int who[N], i;
    const int n = here(who);
    if (S.walk && page != CP_SETUP) {
        change(page, 0);
        return;
    }
    if (page == CP_TURN && mu_contest_turn(&mu_ct) < 0) {   /* a match too many have left: nobody scores */
        page = mu_contest_event_done();
    }
    S.page = mu_ct_page = page;
    S.t = 0;
    switch (page) {
    case CP_SETUP:
        S.window = W_NONE;
        mu_ct_set.preset_count = mu_contest_presets_here();
        mu_ct_set.no_court = mu_contest_no_courts();
        presets_list();
        S.arena = 24;
        ck_stages();
        break;
    case CP_VOTE:
        S.pick = -1;
        S.casts = 0;
        for (i = 0; i < N; i++) {
            S.votes[i] = -1;
            S.at[i] = 0;
        }
        break;
    case CP_FIGHTER:
        S.same = -1;
        for (i = 0; i < N; i++) {
            S.wish[i] = -1;
            S.spot[i] = 0;
        }
        break;
    case CP_COSTUME:
        S.settled = 0;
        for (i = 0; i < n; i++) {   /* a different one each to begin with: every fighter has four */
            mu_ct_player[who[i]].costume = i;
        }
        memset(S.ready, 0, sizeof S.ready);
        break;
    case CP_TURN:
    case CP_CHAMPION: {
        char used[N * sizeof mu_ct_player[0].name + 2] = "0";   /* (the letters are measured by it) */
        int order[N];
        memset(S.ready, 0, sizeof S.ready);
        if (page == CP_TURN && mu_contest_together(mu_ct.event)) {
            break;
        }
        if (page == CP_TURN) {
            strcat(used, name_of(mu_contest_turn(&mu_ct)));
        } else {
            mu_contest_rank(&mu_ct, order);
            strcat(used, name_of(order[0]));
        }
        ck_letters(used);
        break;
    }
    default:
        break;
    }
}

static void dressed_as(int place)
{
    int i;
    for (i = 0; i < N; i++) {
        mu_ct_player[i].character = mu_contest_pool_character(place);
    }
}

/* Everyone plays this one: then a costume each. */
static void dress(int place)
{
    dressed_as(place);
    go(CP_COSTUME);
}

/* ---- drawing: small parts ---- */

static f32 ease(f32 a, f32 b)
{
    const f32 u = (S.t - a) / (b - a);
    return u <= 0.0f ? 0.0f : u >= 1.0f ? 1.0f : 1.0f - (1.0f - u) * (1.0f - u);
}

static CkColor dark(f32 r, f32 g, f32 b, f32 a)
{
    CkColor c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    return c;
}

static void icon(int i, f32 x, f32 y, f32 size)
{
    ck_icon(i, mu_ct_player[i].character, mu_ct_player[i].costume, x, y, size, 1.0f);
}

static void middle(const char* s, f32 y, f32 sx, f32 sy, CkColor c)
{
    ck_text(s, 60.0f, y, 520.0f, 1, sx, sy, c);
}

static void seconds(int limit, f32 y, f32 sx, f32 sy)
{
    const int left = (limit - S.t + 59) / 60;
    sprintf(line_, "%d", left < 0 ? 0 : left);
    ck_text(line_, 290.0f, y, 60.0f, 1, sx, sy, ck_white);
}

static const char* count_of(int event, int value)
{
    sprintf(line_, "%d %s", value, value == 1 ? about[event].one : about[event].more);
    return line_;
}

/* A score as the page shows it. */
static const char* score_of(int event, const MuContestScore* s)
{
    if (!s->have) {
        return "-";
    }
    if (mu_contest_timed(event) && s->finished) {
        sprintf(line_, "%d:%02d.%02d", s->value / 3600, s->value / 60 % 60, s->value % 60 * 100 / 60);
        return line_;
    }
    switch (event) {
    case MU_CE_HOME_RUN: {
        const int tenths = (int) (s->value / 3.048f);   /* centimetres; the game leaves off what is less than a tenth */
        sprintf(line_, "%d.%d ft", tenths / 10, tenths % 10);
        return line_;
    }
    case MU_CE_REACTION:
        sprintf(line_, "%d.%d frames", s->value / 5, s->value % 5 * 2);
        return line_;
    case MU_CE_PHILLIP: {   /* a win: the stocks kept and the damage on the last; a loss: his taken, and his damage */
        const int n = s->value / 1000, much = s->value % 1000;
        sprintf(line_, "%s: %d %s, %d%%", s->finished ? "Won" : "Lost", n,
                s->finished ? (n == 1 ? "stock" : "stocks") : (n == 1 ? "KO" : "KOs"), s->finished ? 999 - much : much);
        return line_;
    }
    case MU_CE_FREE_FOR_ALL:
    case MU_CE_DOUBLES:
    case MU_CE_WAR:
    case MU_CE_TAG:
    case MU_CE_KNOCKBACK:
        if (s->finished) {
            const int n = s->value / 1000;
            sprintf(line_, "%d %s, %d%%", n, n == 1 ? "stock" : "stocks", 999 - s->value % 1000);
        } else {
            sprintf(line_, "Out at %d:%02d", s->value / 3600, s->value / 60 % 60);
        }
        return line_;
    case MU_CE_TENNIS: {   /* its points, as its board has them */
        static const char* const read[5] = { "0", "15", "30", "40", "Advantage" };
        const int n = s->value & 15;
        return s->finished ? "Won" : read[n < 5 ? n : 0];
    }
    case MU_CE_UNDER_FIRE:
        sprintf(line_, "%d.%02d s", s->value / 60, s->value % 60 * 100 / 60);
        return line_;
    default:
        return count_of(event, s->value);
    }
}

const char* mu_contest_score_text(int event, const MuContestScore* s) { return s->have ? score_of(event, s) : ""; }

static const char* round_of(void)
{
    if (mu_ct.deciding) {
        return "Deciding event";
    }
    sprintf(line_, "Event %d of %d", mu_ct.round, mu_contest_rounds(&mu_ct));
    return line_;
}

/* ---- the host's menu ---- */

static const char* row_value(int row)
{
    static const char* const length[5] = { "3 events", "5 events", "7 events", "10 events", "Every event" };
    static const char* const same[3] = { "Off", "Vote", "Random" };
    static const char* const tries[4] = { "1", "1", "2", "3" };
    int i;
    switch (row) {
    case ROW_PICK: return mu_ct_set.pick == MU_CONTEST_VOTE ? "Vote" : "Random";
    case ROW_LENGTH:
        for (i = 0; i < 4 && lengths[i] != mu_ct_set.length; i++) {
        }
        return length[i];
    case ROW_TRIES: return tries[mu_ct_set.tries & 3];
    case ROW_ORDER: return mu_ct_set.order == MU_CONTEST_LEADER_LAST ? "Leader last" : "By port";
    case ROW_SAME: return same[mu_ct_set.same];
    case ROW_DOUBLES: return mu_ct_set.doubles ? "On" : "Off";
    default:
        sprintf(line_, "%d of %d", mu_contest_count_bits(open_events()), MU_CE_EVENTS);
        return line_;
    }
}

static const char* row_tip(void)
{
    static const char* const tries[4] = { "", "One try at each event.", "Your best of two tries counts.",
                                          "Your best of three tries counts." };
    if (open_events() == 0) {
        return "No event can come up: turn one on.";
    }
    if (!drawable()) {
        return "These events need Fox or Falco in the fighter pool.";
    }
    switch (S.row) {
    case ROW_PICK:
        return mu_ct_set.pick == MU_CONTEST_VOTE ? "Everyone votes on each event." : "A wheel of all the events picks each one.";
    case ROW_LENGTH:
        if (mu_ct_set.length > rounds()) {
            sprintf(line_, "Only %d can come up, so the contest has %d.", rounds(), rounds());
            return line_;
        }
        return mu_ct_set.length == 0 ? "Every event that is on, once each." : "How many events the contest has.";
    case ROW_TRIES: return tries[mu_ct_set.tries & 3];
    case ROW_ORDER:
        return mu_ct_set.order == MU_CONTEST_LEADER_LAST ? "Whoever has the most points plays last."
                                                         : "Player 1 first, then 2, 3 and 4.";
    case ROW_SAME:
        if (mu_ct_set.same == MU_CONTEST_SAME_RANDOM) {
            const int n = mu_contest_count_bits(mu_ct_set.fighters);
            sprintf(line_, "A wheel picks one of %d %s, then you pick costumes.", n, n == 1 ? "fighter" : "fighters");
            return line_;
        }
        return mu_ct_set.same == MU_CONTEST_OWN ? "Everyone plays the fighter they came with."
                                                : "You all agree on one fighter, then pick costumes.";
    case ROW_DOUBLES: {
        int who[N];
        return here(who) < N ? "Two against two in every match: only with four players."
               : mu_ct_set.doubles ? "Every match but Free for All is two against two."
                                   : "War Mode, Tag, Random Knockback and Tennis: everyone for themselves.";
    }
    default: return "Choose which events can come up.";
    }
}

static void setup_draw(void)
{
    static const char* const names[ROWS] = { "Events picked by", "Length", "Tries each", "Turn order", "Same fighter", "Doubles", "Events" };
    int i, who[N], n;
    for (i = 0; i < ROWS && S.t >= i * 4; i++) {
        const f32 y = 116.0f + i * 30.0f;
        ck_plate(108.0f, y, 424.0f, i == S.row && S.window == W_NONE, 0.86f, 230.0f, 380.0f, 1.0f);
        ck_text(names[i], 124.0f, y, 0.0f, 0, 0.6f, 0.64f, ck_white);
        ck_text(row_value(i), 340.0f, y, 146.0f, 1, 0.6f, 0.64f, ck_white);
    }
    if (S.t < 20) {
        return;
    }
    n = here(who);
    for (i = 0; i < n; i++) {
        const f32 x = 320.0f + (i - (n - 1) / 2.0f) * 108.0f;
        icon(who[i], x - 18.0f, 338.0f, 26.0f);
        ck_text(name_of(who[i]), x, 338.0f, 60.0f, 0, 0.5f, 0.54f, ck_port[who[i]]);
    }
    middle(row_tip(), 376.0f, 0.56f, 0.6f, ck_grey);
}

/* The Events window: vanilla's in the first column, Training CE's in the next two, the matches in the last. */
enum { COLS = 4 };
static const u8 col_first[COLS + 1] = { 0, MU_CE_EGGS, MU_CE_EGGS + 7, MU_CE_PHILLIP, MU_CE_EVENTS };
static int cursor_event(void) { return col_first[S.col] + S.line; }
static int col_length(int c) { return col_first[c + 1] - col_first[c]; }
static unsigned int presets_on(void) { return mu_contest_presets(&mu_ct_set); }

static void events_draw(void)
{
    const int now = cursor_event();
    int c, i;
    sprintf(line_, "%d of %d", mu_contest_count_bits(open_events()), MU_CE_EVENTS);
    if (!ck_window(20.0f, 88.0f, 620.0f, 404.0f, "EVENTS", line_, S.age)) {
        return;
    }
    if (now == MU_CE_TARGETS) {
        sprintf(line_, "Stages that can come up: %d of %d", mu_contest_count_bits(mu_ct_set.stages), PLACES);
    } else if (now == MU_CE_PHILLIP && fits(now)) {
        sprintf(line_, "%d of %d presets, %d of %d stages can come up", mu_contest_count_bits(presets_on()),
                mu_ct_set.preset_count, mu_contest_count_bits(mu_ct_set.arenas), MU_CONTEST_ARENAS);
    } else if (mu_contest_together(now)) {
        strcpy(line_, now == MU_CE_DOUBLES && !fits(now) ? "Only with four players."
                      : !fits(now) ? "Its court isn't on this PC." : about[now].says);
    } else {
        strcpy(line_, now == MU_CE_PHILLIP ? "Phillip can't play on this PC."
                      : !fits(now) ? "Only when everyone is Fox or Falco."
                      : mu_contest_fox_falco_only(now) ? "Comes up only if the fighter is Fox or Falco." : about[now].says);
    }
    ck_text(line_, 248.0f, 389.0f, 358.0f, 1, 0.46f, 0.5f, ck_grey);
    for (c = 0; c < COLS; c++) {
        const f32 x = 28.0f + c * 147.0f;
        if (c != 2) {
            ck_text(c == 0 ? "Melee" : c == 1 ? "Training CE" : "Matches", x + 4.0f, 125.0f, 0.0f, 0, 0.46f, 0.5f, ck_gold);
        }
        for (i = 0; i < col_length(c); i++) {
            const int e = col_first[c] + i, lit = open_events() >> e & 1;
            const f32 y = 150.0f + i * 24.0f;
            ck_plate(x, y, 143.0f, c == S.col && i == S.line, 0.66f, 0.0f, 0.0f, 1.0f);
            ck_text(mu_contest_event_name(e), x + 10.0f, y, 88.0f, 0, 0.42f, 0.5f, lit ? ck_white : ck_dim);
            ck_text(lit ? "On" : fits(e) ? "Off" : "-", x + 99.0f, y, 24.0f, 1, 0.42f, 0.5f, lit ? ck_green : ck_dim);
        }
    }
}

/* ---- the 25, as the character select has them ---- */

static void cell(int place, f32 top, f32* x, f32* y)
{
    const int line = place / 9;
    *x = 320.0f + (place % 9 - (line == 2 ? 3 : 4)) * 57.0f;
    *y = top + line * 76.0f;
}

static void grid(f32 top, unsigned int lit, const int* cursor, int cursors)
{
    int i, k;
    for (i = 0; i < PLACES; i++) {
        const int on = lit >> i & 1;
        CkColor edge = on ? dark(0.55f, 0.55f, 0.66f, 1.0f) : dark(0.25f, 0.25f, 0.3f, 1.0f);
        f32 x, y;
        cell(i, top, &x, &y);
        for (k = 0; k < cursors; k++) {
            if (cursor[k] >= 0 && S.spot[cursor[k]] == i) {
                edge = cursors == 1 ? dark(1.0f, 0.75f, 0.15f, 1.0f) : ck_port[cursor[k]];
            }
        }
        ck_rect(x - 24.0f, y - 33.0f, x + 24.0f, y + 33.0f, on ? dark(0.2f, 0.22f, 0.36f, 1.0f) : dark(0.05f, 0.05f, 0.08f, 1.0f));
        ck_portrait_of(mu_contest_pool_character(i), 0, x, y, 48.0f, 66.0f, on ? 1.0f : 0.22f);
        ck_outline(x - 27.0f, y - 36.0f, x + 27.0f, y + 36.0f, 7.0f, edge);
    }
}

static int walk(int spot, int key)
{
    static const u8 wide[3] = { 9, 9, 7 };
    int line = spot / 9, c = spot % 9;
    if (key & (K_LEFT | K_RIGHT)) {
        c = (c + (key & K_LEFT ? wide[line] - 1 : 1)) % wide[line];
    } else if (key & (K_UP | K_DOWN)) {
        const int to = (line + (key & K_UP ? 2 : 1)) % 3;
        c += (line == 2) - (to == 2);
        c = c < 0 ? 0 : c >= wide[to] ? wide[to] - 1 : c;
        line = to;
    }
    return line * 9 + c;
}

static unsigned int* pool(void)
{
    return S.window == W_FIGHTERS ? &mu_ct_set.fighters : S.window == W_ARENAS ? &mu_ct_set.arenas : &mu_ct_set.stages;
}

static unsigned int pool_all(void) { return S.window == W_ARENAS ? MU_CONTEST_ALL_ARENAS : MU_CONTEST_ALL_POOL; }

/* ---- the stages of the matches, Phillip's and everyone's, where the stage select has them ---- */

static int arena_length(int row)
{
    int n = 0;
    while (n < 8 && arena_row[row][n] >= 0) {
        n++;
    }
    return n;
}

static void arena_at(int place, int* row, int* col)
{
    for (*row = 0; *row < ARENA_ROWS; (*row)++) {
        for (*col = 0; *col < arena_length(*row); (*col)++) {
            if (arena_row[*row][*col] == place) {
                return;
            }
        }
    }
    *row = *col = 0;
}

static int arena_walk(int place, int key)
{
    int row, col;
    arena_at(place, &row, &col);
    if (key & (K_LEFT | K_RIGHT)) {
        const int n = arena_length(row);
        col = (col + (key & K_LEFT ? n - 1 : 1)) % n;
    } else if (key & (K_UP | K_DOWN)) {   /* to the nearest one: the rows stand in the middle */
        const int was = arena_length(row);
        int n;
        row = (row + (key & K_UP ? ARENA_ROWS - 1 : 1)) % ARENA_ROWS;
        n = arena_length(row);
        col = (2 * col - (was - 1) + n - 1) / 2;
        col = col < 0 ? 0 : col >= n ? n - 1 : col;
    }
    return arena_row[row][col];
}

static void arenas_draw(void)
{
    const unsigned int now = mu_ct_set.arenas;
    int row, col;
    sprintf(line_, "%d of %d", mu_contest_count_bits(now), MU_CONTEST_ARENAS);
    if (!ck_window(48.0f, 88.0f, 592.0f, 404.0f, "MATCHES: STAGES", line_, S.age)) {
        return;
    }
    for (row = 0; row < ARENA_ROWS; row++) {
        const int n = arena_length(row);
        for (col = 0; col < n; col++) {
            const int place = arena_row[row][col], lit = now >> place & 1;
            const f32 x = 320.0f + (col - (n - 1) / 2.0f) * 62.0f, y = 137.0f + row * 50.0f;
            ck_stage(place, x, y, 46.0f, 40.0f, lit ? 1.0f : 0.22f);
            ck_outline(x - 26.0f, y - 23.0f, x + 26.0f, y + 23.0f, 7.0f,
                       place == S.arena ? dark(1.0f, 0.75f, 0.15f, 1.0f)
                       : lit ? dark(0.55f, 0.55f, 0.66f, 1.0f) : dark(0.25f, 0.25f, 0.3f, 1.0f));
        }
    }
    ck_text(arena_name[S.arena], 60.0f, 380.0f, 400.0f, 1, 0.6f, 0.64f, ck_white);
    ck_text(now >> S.arena & 1 ? "On" : "Off", 470.0f, 380.0f, 60.0f, 1, 0.6f, 0.64f, now >> S.arena & 1 ? ck_green : ck_dim);
}

static void pool_draw(void)
{
    const unsigned int now = *pool();
    const int who = host(), spot = S.spot[who], on = now >> spot & 1;
    const char* name = place_name[spot];
    sprintf(line_, "%d of %d", mu_contest_count_bits(now), PLACES);
    if (!ck_window(48.0f, 88.0f, 592.0f, 404.0f, S.window == W_FIGHTERS ? "RANDOM: FIGHTERS" : "BREAK THE TARGETS: STAGES",
                   line_, S.age)) {
        return;
    }
    grid(153.0f, now, &who, 1);
    sprintf(line_, S.window == W_FIGHTERS ? "%s" : name[strlen(name) - 1] == 's' ? "%s' stage" : "%s's stage", name);
    ck_text(line_, 60.0f, 366.0f, 400.0f, 1, 0.6f, 0.64f, ck_white);
    ck_text(on ? "On" : "Off", 470.0f, 366.0f, 60.0f, 1, 0.6f, 0.64f, on ? ck_green : ck_dim);
}

/* Phillip's presets, as the events are. */
static void presets_draw(void)
{
    static const char* const heads[3] = { "Any fighter", "Pros", "Levels" };
    const unsigned int now = presets_on();
    const MuCtPreset* p = &S.his.is[S.his.at[S.his.col][S.his.line]];
    int c, i;
    sprintf(line_, "%d of %d", mu_contest_count_bits(now), mu_ct_set.preset_count);
    if (!ck_window(48.0f, 88.0f, 592.0f, 404.0f, "PHILLIP: PRESETS", line_, S.age)) {
        return;
    }
    for (c = 0; c < 3; c++) {
        const f32 x = 58.0f + c * 177.0f;
        ck_text(heads[c], x + 4.0f, 125.0f, 0.0f, 0, 0.46f, 0.5f, ck_gold);
        for (i = 0; i < S.his.n[c] && i < 8; i++) {
            const int n = S.his.at[c][i], lit = now >> n & 1;
            const f32 y = 152.0f + i * 31.0f;
            ck_plate(x, y, 170.0f, c == S.his.col && i == S.his.line, 0.66f, 0.0f, 0.0f, 1.0f);
            ck_text(S.his.is[n].name, x + 11.0f, y, 106.0f, 0, 0.42f, 0.5f, lit ? ck_white : ck_dim);
            ck_text(lit ? "On" : "Off", x + 119.0f, y, 28.0f, 1, 0.42f, 0.5f, lit ? ck_green : ck_dim);
        }
    }
    if (p->kind == MU_CT_PRO) {
        for (i = 0; i < PLACES && mu_contest_pool_character(i) != p->who; i++) {
        }
        sprintf(line_, "Plays %s like %s.", i < PLACES ? place_name[i] : p->who == CKind_Seak ? "Sheik" : "a fighter", p->name);
    } else {
        strcpy(line_, p->kind == MU_CT_LEVEL ? "Any of 18 fighters. A large download."
                      : p->kind == MU_CT_AUTO ? "His best AI for each fight." : "The simplest of his AIs.");
    }
    ck_text(line_, 58.0f, 385.0f, 340.0f, 1, 0.46f, 0.5f, ck_grey);
}

static void presets_keys(int k)
{
    const int n = S.his.at[S.his.col][S.his.line], all = (int) mu_contest_count_bits(presets_on()) == mu_ct_set.preset_count;
    const unsigned int now = presets_on();
    int guard = 0;
    if (k & (K_UP | K_DOWN)) {
        const int rows = S.his.n[S.his.col];
        S.his.line = (S.his.line + (k & K_UP ? rows - 1 : 1)) % rows;
        sfxMove();
    } else if (k & (K_LEFT | K_RIGHT)) {
        do {
            S.his.col = (S.his.col + (k & K_LEFT ? 2 : 1)) % 3;
        } while (S.his.n[S.his.col] == 0 && ++guard < 3);
        S.his.line = S.his.line < S.his.n[S.his.col] ? S.his.line : S.his.n[S.his.col] - 1;
        sfxMove();
    } else if (k & K_A) {
        if ((now ^ 1u << n) != 0) {
            mu_ct_set.presets = now ^ 1u << n;
            sfxForward();
        } else {
            sfx_no();
        }
    } else if (k & K_X) {
        mu_ct_set.presets = all ? 1u << n : 0xFFFFFFFFu;
        sfxForward();
    } else if (k & (K_B | K_START)) {
        sfxBack();
        S.age = 9;
        S.window = W_EVENTS;
    }
}

static void window_open(int which)
{
    S.window = which;
    S.age = 0;
    sfxForward();
}

static void pool_keys(int k)
{
    unsigned int* p = pool();
    int* at = S.window == W_ARENAS ? &S.arena : &S.spot[host()];
    if (k & (K_LEFT | K_RIGHT | K_UP | K_DOWN)) {
        *at = S.window == W_ARENAS ? arena_walk(*at, k) : walk(*at, k);
        sfxMove();
    } else if (k & K_A) {
        if ((*p ^ 1u << *at) != 0) {   /* there is always one left */
            *p ^= 1u << *at;
            sfxForward();
        } else {
            sfx_no();
        }
    } else if (k & K_X) {   /* every one, or only this one */
        *p = *p == pool_all() ? 1u << *at : pool_all();
        sfxForward();
    } else if (k & (K_B | K_START)) {
        sfxBack();
        S.age = 9;
        S.window = S.window == W_FIGHTERS ? W_NONE : W_EVENTS;
    }
}

static int has_arena(int e) { return e >= MU_CE_PHILLIP && !mu_contest_court(e); }

static void events_keys(int k)
{
    const int e = cursor_event();
    if (k & (K_UP | K_DOWN)) {
        S.line = (S.line + (k & K_UP ? col_length(S.col) - 1 : 1)) % col_length(S.col);
        sfxMove();
    } else if (k & (K_LEFT | K_RIGHT)) {
        S.col = (S.col + (k & K_LEFT ? COLS - 1 : 1)) % COLS;
        S.line = S.line < col_length(S.col) ? S.line : col_length(S.col) - 1;
        sfxMove();
    } else if ((k & K_X) && e == MU_CE_TARGETS) {
        window_open(W_STAGES);
    } else if ((k & K_X) && e == MU_CE_PHILLIP && fits(e)) {
        window_open(W_PRESETS);
    } else if ((k & K_Y) && has_arena(e) && fits(e)) {
        window_open(W_ARENAS);
    } else if (k & K_A) {
        const unsigned int was = mu_ct_set.events;
        mu_ct_set.events ^= 1u << e;
        if (!fits(e) || open_events() == 0) {
            mu_ct_set.events = was;
            sfx_no();
        } else {
            sfxForward();
        }
    } else if (k & (K_B | K_START)) {
        sfxBack();
        S.window = W_NONE;
    }
}

static void setup_keys(void)
{
    const int k = keys[host()];
    const int d = k & K_LEFT ? -1 : k & K_RIGHT ? 1 : 0;
    int i;
    S.age++;
    if (S.window == W_EVENTS) {
        if (S.age >= 9) {
            events_keys(k);
        }
        return;
    }
    if (S.window != W_NONE) {
        if (S.age >= 9 && S.window == W_PRESETS) {
            presets_keys(k);
        } else if (S.age >= 9) {
            pool_keys(k);
        }
        return;
    }
    if (S.t < 20) {
        return;
    }
    if (k & (K_UP | K_DOWN)) {
        S.row = (S.row + (k & K_UP ? ROWS - 1 : 1)) % ROWS;
        sfxMove();
    } else if (d != 0 && S.row != ROW_EVENTS) {
        switch (S.row) {
        case ROW_PICK: mu_ct_set.pick ^= 1; break;
        case ROW_LENGTH:
            for (i = 0; i < 4 && lengths[i] != mu_ct_set.length; i++) {
            }
            mu_ct_set.length = lengths[(i + d + 5) % 5];
            break;
        case ROW_TRIES: mu_ct_set.tries = (mu_ct_set.tries - 1 + d + 3) % 3 + 1; break;
        case ROW_ORDER: mu_ct_set.order ^= 1; break;
        case ROW_DOUBLES: mu_ct_set.doubles ^= 1; break;
        default: mu_ct_set.same = (mu_ct_set.same + d + 3) % 3; break;
        }
        sfxMove();
    } else if ((k & K_X) && S.row == ROW_SAME && mu_ct_set.same == MU_CONTEST_SAME_RANDOM) {
        window_open(W_FIGHTERS);
    } else if ((k & K_A) && S.row == ROW_EVENTS) {
        window_open(W_EVENTS);
    } else if (k & K_START) {
        if (!drawable() || !mu_contest_ready()) {
            sfx_no();
            return;
        }
        sfxForward();
        if (mu_ct_set.same == MU_CONTEST_SAME_VOTE) {
            go(CP_FIGHTER);
        } else if (mu_ct_set.same == MU_CONTEST_SAME_RANDOM) {
            mu_ct_wheel_fighter = mu_contest_same_fighter(&mu_ct, 0, MU_CONTEST_FAST);
            go(CP_WHEEL);
        } else {
            go(mu_contest_go_next());
        }
    } else if (k & K_B) {
        sfxBack();
        S.leaving = 1;
        mu_contest_leave();
    }
}

/* ---- one fighter for everyone ---- */

static void fighter_draw(void)
{
    unsigned int lit = 0;
    int i, k, who[N], cursor[N];
    const int n = here(who);
    for (i = 0; i < PLACES; i++) {
        lit |= (unsigned) (could(i) && (S.same < 0 || S.same == i)) << i;
    }
    for (i = 0; i < n; i++) {
        cursor[i] = S.same < 0 ? who[i] : -1;
    }
    grid(136.0f, lit, cursor, n);
    for (i = 0; i < PLACES; i++) {
        f32 x, y;
        cell(i, 136.0f, &x, &y);
        for (k = 0; k < n; k++) {
            int before = 0, q;
            if (S.wish[who[k]] != i) {
                continue;
            }
            for (q = 0; q < k; q++) {
                before += S.wish[who[q]] == i;
            }
            {
                const f32 X = x - 12.0f + (before % 2) * 24.0f, Y = y + 21.0f - (before >> 1) * 23.0f;
                ck_rect(X - 11.0f, Y - 11.0f, X + 11.0f, Y + 11.0f, ck_port[who[k]]);
                ck_rect(X - 9.5f, Y - 9.5f, X + 9.5f, Y + 9.5f, dark(0.06f, 0.06f, 0.1f, 1.0f));
                icon(who[k], X, Y, 18.0f);
            }
        }
    }
    middle(place_name[S.same >= 0 ? S.same : S.spot[host()]], 344.0f, 0.7f, 0.74f, S.same >= 0 ? ck_gold : ck_white);
    if (S.same >= 0) {
        sprintf(line_, "Everyone plays %s.", place_name[S.same]);
        middle(line_, 376.0f, 0.56f, 0.6f, ck_grey);
    } else {
        middle("It ends when everyone is on the same one.", 368.0f, 0.5f, 0.54f, ck_grey);
        seconds(FIGHTER_TIME, 391.0f, 0.7f, 0.76f);
    }
}

static void fighter_keys(void)
{
    int i, who[N], level = 1;
    const int n = here(who);
    if (S.same >= 0) {
        if (S.t == 80) {
            dress(S.same);
        }
        return;
    }
    for (i = 0; i < n; i++) {
        const int p = who[i], k = keys[p];
        if (k & (K_LEFT | K_RIGHT | K_UP | K_DOWN)) {
            S.spot[p] = walk(S.spot[p], k);
            sfxMove();
        } else if (k & K_A) {
            if (could(S.spot[p])) {
                S.wish[p] = S.spot[p];
                sfxForward();
            } else {
                sfx_no();
            }
        } else if ((k & K_B) && S.wish[p] >= 0) {
            S.wish[p] = -1;
            sfxBack();
        }
        level &= S.wish[p] >= 0 && S.wish[p] == S.wish[who[0]];
    }
    if (level || S.t >= FIGHTER_TIME) {
        S.same = mu_contest_same_fighter(&mu_ct, S.wish, MU_CONTEST_FAST);
        S.t = 0;
        sfxForward();
    }
}

static int costumes_of(int i)
{
    const MuContestPlayer* p = &mu_ct_player[i];
    int n = 0, k = 0;
    do {
        k = mu_cosmetics_next(i, p->character, k, 1);
        n++;
    } while (k != 0 && n < 32);
    return n;
}

static void costume_draw(void)
{
    int k, who[N];
    const int n = here(who);
    for (k = 0; k < n && S.t >= k * 4; k++) {
        const int i = who[k];
        const MuContestPlayer* p = &mu_ct_player[i];
        const f32 x = 320.0f + (k - (n - 1) / 2.0f) * 128.0f, e = 1.0f - ease(k * 4.0f, k * 4.0f + 12.0f);
        ck_portrait(i, p->character, p->costume, x, 222.0f + 14.0f * e, 150.0f);
        ck_text(name_of(i), x - 55.0f, 118.0f, 110.0f, 1, 0.6f, 0.64f, ck_port[i]);
        icon(i, x, 318.0f, 28.0f);
        if (S.ready[i]) {
            ck_text("Ready", x - 55.0f, 348.0f, 110.0f, 1, 0.56f, 0.6f, ck_gold);
        } else {
            sprintf(line_, "%d of %d", p->costume + 1, costumes_of(i));
            ck_text(line_, x - 55.0f, 348.0f, 110.0f, 1, 0.5f, 0.54f, ck_grey);
            ck_text("<", x - 44.0f, 318.0f, 20.0f, 1, 0.6f, 0.64f, ck_gold);
            ck_text(">", x + 24.0f, 318.0f, 20.0f, 1, 0.6f, 0.64f, ck_gold);
        }
    }
    seconds(COSTUME_TIME, 386.0f, 0.7f, 0.76f);
}

/* On to the next costume nobody is ready in. A player still choosing who has it gets this one's: with four costumes and
 * four players everyone can still change. */
static void costume_change(int i, int step)
{
    MuContestPlayer* p = &mu_ct_player[i];
    const int old = p->costume;
    int k = old, q, taken, guard = 0;
    do {
        k = mu_cosmetics_next(i, p->character, k, step);
        for (taken = 0, q = 0; q < N; q++) {
            taken |= mu_ct_player[q].kind == 1 && q != i && S.ready[q] && mu_ct_player[q].costume == k;
        }
    } while (taken && k != old && ++guard < 40);
    for (q = 0; q < N; q++) {
        if (q != i && mu_ct_player[q].kind == 1 && mu_ct_player[q].costume == k && !taken) {
            mu_ct_player[q].costume = old;
        }
    }
    p->costume = taken ? old : k;
}

static void costume_keys(void)
{
    int k, who[N], all = 1;
    const int n = here(who);
    if (S.settled) {
        if (S.t - S.settled >= 50) {
            mu_contest_dressed();
            go(mu_contest_go_next());
        }
        return;
    }
    for (k = 0; k < n; k++) {
        const int i = who[k];
        if (S.t >= COSTUME_TIME) {
            S.ready[i] = 1;
        } else if ((keys[i] & (K_LEFT | K_RIGHT)) && !S.ready[i]) {
            costume_change(i, keys[i] & K_LEFT ? -1 : 1);
            sfxMove();
        } else if ((keys[i] & (K_A | K_START)) && !S.ready[i] && S.t > 8) {
            S.ready[i] = 1;
            sfxForward();
        } else if ((keys[i] & K_B) && S.ready[i]) {
            S.ready[i] = 0;
            sfxBack();
        }
        all &= S.ready[i];
    }
    if (all) {
        S.settled = S.t;
    }
}

/* ---- the vote for an event ---- */

static void vote_draw(void)
{
    int i, k, who[N], shown = -1;
    const int n = here(who);
    middle(round_of(), 100.0f, 0.5f, 0.54f, ck_grey);
    for (i = 0; i < mu_ct.listed; i++) {
        const f32 y = 142.0f + i * 50.0f;
        const int chosen = S.pick == i, off = S.pick >= 0 && !chosen;
        const char* name = mu_contest_event_name(mu_ct.list[i]);
        f32 x = 24.0f;
        int lit = chosen, on = 0;
        for (k = 0; S.pick < 0 && k < n; k++) {
            lit |= S.votes[who[k]] < 0 && S.at[who[k]] == i;
        }
        ck_plate(108.0f, y, 424.0f, lit, 1.15f, 0.0f, 0.0f, off ? 0.45f : 1.0f);
        ck_text(name, 128.0f, y, 240.0f, 0, 0.6f, 0.64f, off ? ck_dim : chosen ? ck_gold : ck_white);
        x += ck_width(name, 0.6f) > 240.0f ? 240.0f : ck_width(name, 0.6f);
        for (k = 0; k < S.casts; k++) {   /* right after the name, in the order they voted */
            if (S.votes[S.cast[k]] == i) {
                icon(S.cast[k], 128.0f + x, y, 24.0f);
                x += 27.0f;
            }
        }
        for (k = 0; n > 1 && S.pick < 0 && k < n; k++) {   /* several on one PC: whose cursor is here */
            if (S.votes[who[k]] < 0 && S.at[who[k]] == i) {
                ck_text(name_of(who[k]), 470.0f - 26.0f * on++, y, 24.0f, 1, 0.42f, 0.5f, ck_port[who[k]]);
            }
        }
    }
    shown = S.pick >= 0 ? S.pick : S.at[host()];
    middle(about[mu_ct.list[shown]].says, 350.0f, 0.56f, 0.6f, ck_grey);
    if (S.pick < 0) {
        seconds(VOTE_TIME, 386.0f, 0.8f, 0.86f);
    }
}

static void vote_keys(void)
{
    int i, k, who[N], all = 1;
    const int n = here(who);
    if (S.pick >= 0) {
        if (S.t == 80) {
            go(CP_TURN);
        }
        return;
    }
    for (k = 0; k < n; k++) {
        const int p = who[k], key = keys[p];
        if (S.votes[p] < 0 && (key & (K_UP | K_DOWN))) {
            S.at[p] = (S.at[p] + (key & K_UP ? mu_ct.listed - 1 : 1)) % mu_ct.listed;
            sfxMove();
        } else if (S.votes[p] < 0 && (key & K_A) && S.t > 8) {
            S.votes[p] = S.at[p];
            S.cast[S.casts++] = p;
            sfxForward();
        } else if (S.votes[p] >= 0 && (key & K_B)) {
            for (i = 0; i < S.casts && S.cast[i] != p; i++) {
            }
            for (S.casts--; i < S.casts; i++) {
                S.cast[i] = S.cast[i + 1];
            }
            S.votes[p] = -1;
            sfxBack();
        }
        all &= S.votes[p] >= 0;
    }
    if (all || S.t >= VOTE_TIME) {
        mu_contest_voted(&mu_ct, S.votes);
        for (i = 0; i < mu_ct.listed; i++) {
            if (mu_ct.list[i] == mu_ct.event) {
                S.pick = i;
            }
        }
        S.t = 0;
    }
}

/* ---- the wheel ---- */

#define WX0 205.0f
#define WX1 435.0f
#define WY0 172.0f
#define WY1 266.0f

static void wheel_make(void)
{
    int i, n = 0, to = 0;
    const int fighter = mu_ct_wheel_fighter;
    const unsigned int open = mu_contest_open(&mu_ct.set, mu_ct.only_fast, mu_contest_here(&mu_ct)) | 1u << (mu_ct.event < 0 ? 0 : mu_ct.event);
    int place[MU_CE_EVENTS > PLACES ? MU_CE_EVENTS : PLACES];
    if (fighter >= 0) {
        for (i = 0; i < PLACES; i++) {
            if (mu_ct_set.fighters >> i & 1) {
                place[n++] = i;
            }
        }
    } else {
        for (i = 0; i < MU_CE_EVENTS; i++) {
            if (open >> i & 1) {
                place[n++] = i;
            }
        }
    }
    for (i = n - 1; i > 0; i--) {   /* a new order each time */
        const int k = HSD_Randi(i + 1), q = place[i];
        place[i] = place[k];
        place[k] = q;
    }
    for (i = 0; i < n; i++) {
        S.wheel[i].name = fighter >= 0 ? place_name[place[i]] : mu_contest_event_name(place[i]);
        S.wheel[i].can = fighter >= 0 ? could(place[i]) : place[i] == mu_ct.event || !(mu_ct.played >> place[i] & 1);
        if (place[i] == (fighter >= 0 ? fighter : mu_ct.event)) {
            to = i;
        }
    }
    S.wheel_n = n;
    S.wheel_to = to;
    for (S.wheel_rows = to; n > 0 && S.wheel_rows < 34; S.wheel_rows += n) {
    }
    S.wheel_seen = 0;
}

static f32 wheel_turned(void)
{
    f32 u = (S.t - WHEEL_OPEN) / (f32) (WHEEL_STOP - WHEEL_OPEN);
    u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
    return S.wheel_rows * (1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u));
}

static void wheel_draw(void)
{
    const CkColor line = { 0.64f, 0.62f, 0.72f, 1.0f };
    const f32 u = S.t >= WHEEL_OPEN ? 1.0f : S.t / (f32) WHEEL_OPEN, mid = (WY0 + WY1) / 2, half = (WY1 - WY0) / 2 * u;
    const int won = S.t >= WHEEL_STOP, slices = 20;
    int i;
    if (won && S.fighters) {
        sprintf(line_, "Everyone plays %s.", S.wheel[S.wheel_to].name);
        middle(line_, 97.0f, 0.5f, 0.54f, ck_white);
    } else if (S.fighters) {
        middle("One fighter for everyone", 97.0f, 0.5f, 0.54f, ck_grey);
    } else {
        middle(won ? about[mu_ct.event].says : round_of(), 97.0f, 0.5f, 0.54f, won ? ck_white : ck_grey);
    }
    if (half < 0.5f) {
        return;
    }
    for (i = 0; i < slices; i++) {   /* a drum: a row's height and light go by how far round it is */
        const f32 a = -half + 2.0f * half * i / slices, r = (a + half / slices) / half;
        const f32 k = r * r < 1.0f ? sqrtf(1.0f - r * r) : 0.0f;
        ck_rect(WX0 + 2.0f, mid + a, WX1 - 2.0f, mid + a + 2.0f * half / slices + 0.3f,
                dark(0.03f + 0.1f * k, 0.03f + 0.1f * k, 0.06f + 0.17f * k, 0.95f));
    }
    if (u >= 1.0f && S.wheel_n > 0) {
        const f32 at = wheel_turned();
        const int near = (int) (at + 0.5f);
        for (i = near - 3; i <= near + 3; i++) {
            const f32 a = (i - at) * 0.56f, c = cosf(a);
            const int q = ((i % S.wheel_n) + S.wheel_n) % S.wheel_n;
            CkColor col = won && i == near ? ck_gold : S.wheel[q].can ? ck_white : ck_dim;
            if (a > 1.42f || a < -1.42f) {
                continue;
            }
            col.a = (won && i != near ? 0.3f : 1.0f) * c;
            ck_text(S.wheel[q].name, WX0 + 14.0f, mid + 41.0f * sinf(a), WX1 - WX0 - 28.0f, 1, 0.58f, 0.64f * c, col);
        }
        ck_outline(WX0 + 5.0f, mid - 14.0f, WX1 - 5.0f, mid + 14.0f, 7.0f,   /* the row that counts */
                   won && S.t < WHEEL_STOP + 40 && S.t % 10 < 5 ? dark(1.0f, 1.0f, 0.8f, 1.0f) : dark(0.95f, 0.7f, 0.15f, 1.0f));
    }
    if (half > 7.0f) {
        ck_outline(WX0 - 1.0f, mid - half - 1.0f, WX1 + 1.0f, mid + half + 1.0f, 8.0f, line);
    }
}

static void wheel_step(void)
{
    const int row = (int) (wheel_turned() + 0.5f);
    if (row != S.wheel_seen && S.t < WHEEL_STOP) {
        S.wheel_seen = row;
        sfxMove();
    }
    if (S.t == WHEEL_STOP) {
        sfxForward();
    }
    if (S.t >= WHEEL_STOP + WHEEL_AFTER) {
        if (mu_ct_wheel_fighter >= 0) {
            const int place = mu_ct_wheel_fighter;
            mu_ct_wheel_fighter = -1;
            dressed_as(place);
            change(CP_COSTUME, 0);
        } else {
            change(CP_TURN, 0);
        }
    }
}

/* ---- whose turn it is ---- */

/* Against Phillip: who he is, how far his AIs are, and the stage. */
static void phillip_draw(void)
{
    const int state = mu_contest_phillip_state(), kind = mu_contest_phillip_kind();
    if (kind >= 0) {
        ck_portrait_of(kind, mu_contest_phillip_costume(&mu_ct_player[mu_contest_turn(&mu_ct)]), 566.0f, 226.0f, 48.0f, 66.0f, 1.0f);
        ck_outline(539.0f, 190.0f, 593.0f, 262.0f, 7.0f, dark(0.55f, 0.55f, 0.66f, 1.0f));
        ck_text(state == CPH_NONE ? "Level 9" : mu_contest_phillip_name(), 526.0f, 276.0f, 80.0f, 1, 0.46f, 0.5f, ck_white);
    }
    sprintf(line_, "On %s", arena_name[mu_ct.arena < 0 ? 24 : mu_ct.arena]);
    ck_text(line_, 300.0f, 338.0f, 220.0f, 1, 0.5f, 0.54f, ck_white);
    if (state == CPH_NONE) {
        middle("Phillip has no AI here: a level 9 CPU plays.", 372.0f, 0.5f, 0.54f, ck_grey);
    } else if (state == CPH_GETTING) {
        sprintf(line_, "Getting Phillip ready: %d%%", mu_contest_phillip_percent());
        middle(line_, 372.0f, 0.5f, 0.54f, ck_gold);
    } else if (state == CPH_LISTING) {
        middle("Looking for Phillip's AIs...", 372.0f, 0.5f, 0.54f, ck_gold);
    }
}

/* A match everyone is in: who plays, side by side, and who is ready. */
static int entrants(int* who)
{
    int i, n = 0;
    const int sides = mu_contest_sided(&mu_ct) && mu_contest_entrants(&mu_ct) > 2;
    int side;
    for (side = 0; side < 2; side++) {
        for (i = 0; i < N; i++) {
            if (mu_contest_enters(&mu_ct, i) && (sides ? mu_ct.side[i] : 0) == side) {
                who[n++] = i;
            }
        }
    }
    return n;
}

static void match_draw(void)
{
    int who[N], kind[N], costume[N], k, left = 0;
    const int n = entrants(who), sides = mu_contest_sided(&mu_ct) && n > 2;
    for (k = 0; k < n; k++) {
        const MuContestPlayer* p = &mu_ct_player[who[k]];
        kind[k] = p->character;
        costume[k] = sides ? mu_slippi_team_costume(mu_ct.side[who[k]] + 1, p->character) : p->costume;
        left += sides && mu_ct.side[who[k]] == 0;
    }
    middle(mu_contest_event_name(mu_ct.event), 86.0f, 0.8f, 0.86f, ck_gold);
    middle(about[mu_ct.event].says, 116.0f, 0.56f, 0.6f, ck_grey);
    for (k = 0; k < n && S.t >= 6 + k * 4; k++) {
        const int i = who[k];
        /* the two sides stand apart, with the "VS" between them */
        const f32 x = 320.0f + (k - (n - 1) / 2.0f) * 128.0f + (!sides ? 0.0f : k < left ? -22.0f : 22.0f);
        const f32 e = 1.0f - ease(6.0f + k * 4.0f, 18.0f + k * 4.0f);
        ck_portrait(i, kind[k], costume[k], x, 212.0f + 14.0f * e, 116.0f);
        ck_text(name_of(i), x - 58.0f, 144.0f, 116.0f, 1, 0.6f, 0.64f, sides ? ck_port[mu_ct.side[i]] : ck_port[i]);
        if (S.ready[i]) {
            ck_text("Ready", x - 55.0f, 286.0f, 110.0f, 1, 0.56f, 0.6f, ck_gold);
        }
    }
    if (S.t < 30) {
        return;
    }
    if (sides) {
        ck_text("VS", 320.0f + (left - n / 2.0f) * 128.0f - 25.0f, 212.0f, 50.0f, 1, 0.8f, 0.86f, ck_white);
    }
    if (mu_ct.arena >= 0) {
        sprintf(line_, "On %s", arena_name[mu_ct.arena]);
        middle(line_, 318.0f, 0.5f, 0.54f, ck_white);
    }
    seconds(READY_TIME, 350.0f, 0.7f, 0.76f);
}

static void match_keys(void)
{
    int who[N], k, all = 1;
    const int n = entrants(who);
    if (S.t <= 30 || S.leaving) {
        return;
    }
    for (k = 0; k < n; k++) {
        const int i = who[k];
        if (!S.ready[i] && (keys[i] & (K_A | K_START))) {
            S.ready[i] = 1;
            sfxForward();
        } else if (S.ready[i] && (keys[i] & K_B)) {
            S.ready[i] = 0;
            sfxBack();
        }
        all &= S.ready[i];
    }
    if (all || S.t >= READY_TIME) {
        S.leaving = 1;
        mu_contest_play();
    }
}

static void turn_draw(void)
{
    const int i = mu_contest_turn(&mu_ct);
    int k, n = 0, best = -1, kind[N], costume[N];
    if (i < 0) {
        return;
    }
    if (mu_contest_together(mu_ct.event)) {
        match_draw();
        return;
    }
    for (k = mu_ct.at; k < mu_ct.turn_count; k++) {
        const int p = mu_ct.turns[k];
        if (mu_ct.present[p]) {
            kind[n] = mu_ct_player[p].character;
            costume[n++] = mu_ct_player[p].costume;
        }
    }
    ck_people(kind, costume, n);
    middle(mu_contest_event_name(mu_ct.event), 126.0f, 0.8f, 0.86f, ck_gold);
    if (mu_ct.event == MU_CE_TARGETS && mu_ct.stage >= 0) {
        const char* s = place_name[mu_ct.stage];
        sprintf(line_, s[strlen(s) - 1] == 's' ? "Break all ten as fast as you can on %s' stage."
                                               : "Break all ten as fast as you can on %s's stage.", s);
        middle(line_, 156.0f, 0.56f, 0.6f, ck_grey);
    } else {
        middle(about[mu_ct.event].says, 156.0f, 0.56f, 0.6f, ck_grey);
    }
    if (S.t < 6) {
        return;
    }
    ck_portrait(i, mu_ct_player[i].character, mu_ct_player[i].costume, 220.0f - 60.0f * (1.0f - ease(6.0f, 18.0f)), 272.0f, 176.0f);
    ck_name(name_of(i), 410.0f, 226.0f, 34.0f, 220.0f, ck_port[i], S.t - 14);
    if (S.t <= 30) {
        return;
    }
    for (k = 0; k < N; k++) {   /* the best so far: the player's own first try is not one to beat */
        if (k != i && mu_ct.best[k].have && (best < 0 || mu_contest_beats(mu_ct.event, &mu_ct.best[k], &mu_ct.best[best]))) {
            best = k;
        }
    }
    ck_text(best >= 0 ? "Score to beat" : "First to play", 300.0f, 276.0f, 220.0f, 1, 0.56f, 0.6f, ck_grey);
    if (best >= 0) {
        icon(best, 340.0f, 306.0f, 24.0f);
        ck_text(score_of(mu_ct.event, &mu_ct.best[best]), 358.0f, 306.0f, 160.0f, 0, 0.7f, 0.74f, ck_white);
    }
    if (mu_ct.event == MU_CE_PHILLIP) {
        phillip_draw();
    } else if (mu_ct.set.tries > 1) {
        const int left = mu_ct.tries_left;
        if (left == mu_ct.set.tries) {
            sprintf(line_, "Best of %d tries", mu_ct.set.tries);
        } else {
            sprintf(line_, "Try %d of %d", mu_ct.set.tries - left + 1, mu_ct.set.tries);
        }
        ck_text(line_, 300.0f, 338.0f, 220.0f, 1, 0.5f, 0.54f, ck_white);
    }
}

static void turn_keys(void)
{
    const int i = mu_contest_turn(&mu_ct);
    if (i >= 0 && mu_contest_together(mu_ct.event)) {
        match_keys();
        return;
    }
    if (i >= 0 && mu_ct.event == MU_CE_PHILLIP) {
        S.waits = mu_contest_phillip_page(S.t) < CPH_READY;
        if (S.waits) {
            if (S.t > 30 && (keys[i] & K_X)) {
                sfxForward();
                mu_contest_phillip_skip();
            }
            return;
        }
    }
    if (i >= 0 && S.t > 30 && !S.leaving && (keys[i] & (K_A | K_START))) {
        sfxForward();
        S.leaving = 1;
        mu_contest_play();
    }
}

/* ---- the standings: the event's scores best first, then the points go to the totals and the rows change places ---- */

static void result_draw(void)
{
    int score[N], total[N], who[N], i, k, top = 0;
    const int n = here(who);
    const f32 move = ease(120.0f, 144.0f), count = S.t < 70 ? 0.0f : S.t > 100 ? 1.0f : (S.t - 70) / 30.0f;
    for (i = 0; i < n; i++) {
        for (k = i; k > 0 && mu_contest_beats(mu_ct.event, &mu_ct.best[who[i]], &mu_ct.best[score[k - 1]]); k--) {
            score[k] = score[k - 1];
        }
        score[k] = who[i];
        top = mu_ct.total[who[i]] > top ? mu_ct.total[who[i]] : top;
    }
    mu_contest_rank(&mu_ct, total);
    if (S.t > 20) {
        ck_text("Score", 300.0f, 103.0f, 120.0f, 1, 0.46f, 0.5f, ck_grey);
        ck_text("Points", 400.0f, 103.0f, 90.0f, 1, 0.46f, 0.5f, ck_grey);
    }
    for (k = 0; k < n; k++) {
        const int p = score[k];
        int to = 0, place = 1, overall = 1, q;
        f32 y;
        if (S.t < 6 + (n - 1 - k) * 10) {   /* last place first */
            continue;
        }
        for (q = 0; q < n; q++) {
            to = total[q] == p ? q : to;
            place += mu_contest_beats(mu_ct.event, &mu_ct.best[who[q]], &mu_ct.best[p]);
            overall += mu_ct.total[who[q]] > mu_ct.total[p];
        }
        y = 134.0f + (k + (to - k) * move) * 54.0f;
        ck_plate(96.0f, y, 448.0f, move >= 1.0f && mu_ct.total[p] == top, 1.25f, 0.0f, 0.0f, 1.0f);
        sprintf(line_, "%d", move < 1.0f ? place : overall);
        ck_text(line_, 108.0f, y, 30.0f, 1, 0.8f, 0.86f, ck_white);
        icon(p, 160.0f, y, 32.0f);
        ck_text(name_of(p), 186.0f, y, 110.0f, 0, 0.6f, 0.64f, ck_port[p]);
        ck_text(score_of(mu_ct.event, &mu_ct.best[p]), 300.0f, y, 120.0f, 1, 0.56f, 0.6f, place == 1 ? ck_gold : ck_white);
        sprintf(line_, "%d", mu_ct.total[p] - mu_ct.gained[p] + (int) (mu_ct.gained[p] * count + 0.5f));
        ck_text(line_, 414.0f, y, 60.0f, 1, 0.8f, 0.86f, ck_white);
        if (S.t > 50 && S.t < 118 && mu_ct.gained[p] != 0) {
            sprintf(line_, "+%d", mu_ct.gained[p]);
            ck_text(line_, 462.0f, y, 40.0f, 1, 0.56f, 0.6f, ck_green);
        }
    }
    if (S.t > 144) {
        middle(round_of(), 356.0f, 0.56f, 0.6f, ck_grey);
    }
}

static void result_keys(void)
{
    if (!anyone(K_A | K_START)) {
        return;
    }
    sfxForward();
    if (S.t < 144) {
        S.t = 144;
    } else {
        go(mu_contest_go_next());
    }
}

/* ---- the champion ---- */

static void champion_draw(void)
{
    int order[N], k;
    const int n = mu_contest_rank(&mu_ct, order), w = order[0];
    if (S.t > 84) {
        ck_portrait(w, mu_ct_player[w].character, mu_ct_player[w].costume, 320.0f, 222.0f, 104.0f * ease(84.0f, 98.0f));
    }
    ck_champion(S.t);
    ck_name(name_of(w), 320.0f, 372.0f, 28.0f, 200.0f, ck_port[w], S.t - 112);
    for (k = 0; S.t > 130 && k < n; k++) {
        const int i = order[k];
        const f32 x = k % 2 ? 470.0f : 60.0f, y = 300.0f + (k >> 1) * 38.0f;
        sprintf(line_, "%d", k + 1);
        ck_text(line_, x, y, 16.0f, 0, 0.56f, 0.6f, ck_grey);
        icon(i, x + 32.0f, y, 26.0f);
        ck_text(name_of(i), x + 50.0f, y, 48.0f, 0, 0.5f, 0.54f, ck_port[i]);
        sprintf(line_, "%d", mu_ct.total[i]);
        ck_text(line_, x + 96.0f, y, 26.0f, 2, 0.6f, 0.64f, ck_white);
    }
}

static void champion_keys(void)
{
    if (S.t > 130 && anyone(K_A | K_START)) {
        sfxForward();
        if (mu_contest_in_room()) {   /* back to the room */
            S.leaving = 1;
            mu_contest_leave();
            return;
        }
        mu_contest_as_came();
        go(CP_SETUP);
    }
}

/* ---- the scene ---- */

static const char* title(int behind)   /* behind: the stage's page */
{
    switch (S.page) {
    case CP_SETUP:
        if (!behind) {
            return "Set up the contest.";
        }
        /* fall through */
    case CP_WAIT:
        sprintf(line_, "%s is setting up the contest.", name_of(host()));
        return line_;
    case CP_VOTE: return "Vote for the next event.";
    case CP_WHEEL: return S.fighters ? "The fighter is..." : "The next event is...";
    case CP_FIGHTER: return "Agree on one fighter.";
    case CP_COSTUME: return "Choose your costume.";
    default: return mu_contest_event_name(mu_ct.event);
    }
}

static void hints(void)
{
    const char* says[4];
    char who[48];
    int n = 0, i, all = 1, age = S.t;
    switch (S.page) {
    case CP_SETUP:
        if (S.window == W_NONE) {
            says[n++] = "START - Begin";
            if (S.row == ROW_SAME && mu_ct_set.same == MU_CONTEST_SAME_RANDOM) {
                says[n++] = "X - Fighters";
            }
            says[n++] = "B - Back";
        } else {
            says[n++] = "A - On / Off";
            if (S.window == W_PRESETS) {
                says[n++] = mu_contest_count_bits(presets_on()) == mu_ct_set.preset_count ? "X - Only this one" : "X - All on";
            } else if (S.window != W_EVENTS) {
                says[n++] = *pool() == pool_all() ? "X - Only this one" : "X - All on";
            } else if (cursor_event() == MU_CE_TARGETS) {
                says[n++] = "X - Stages";
            } else if (cursor_event() == MU_CE_PHILLIP && fits(MU_CE_PHILLIP)) {
                says[n++] = "X - Presets";
                says[n++] = "Y - Stages";
            } else if (has_arena(cursor_event()) && fits(cursor_event())) {
                says[n++] = "Y - Stages";
            }
            says[n++] = "B - Done";
        }
        break;
    case CP_VOTE:
    case CP_FIGHTER:
        if (S.page == CP_VOTE || S.same < 0) {
            says[n++] = "A - Vote";
            says[n++] = "B - Take back";
        }
        break;
    case CP_COSTUME:
        for (i = 0; i < N; i++) {
            all &= mu_ct_player[i].kind != 1 || S.ready[i];
        }
        says[n++] = all ? "B - Change" : "A - Ready";
        break;
    case CP_TURN:
        i = mu_contest_turn(&mu_ct);
        if (i >= 0 && mu_contest_together(mu_ct.event)) {
            says[n++] = "A - Ready";
            break;
        }
        if (S.waits) {
            says[n++] = "X - Fight a CPU instead";
            break;
        }
        sprintf(who, "START - %s is ready", i < 0 ? "" : name_of(i));
        says[n++] = who;
        break;
    case CP_RESULT: says[n++] = "A - Next"; break;
    case CP_CHAMPION:
        if (S.t > 130) {
            says[n++] = "A - Finish";
            age = S.t - 130;
        }
        break;
    default: break;
    }
    ck_hints(says, n, age);
}

static void scene_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) gobj;
    (void) pass;
    ck_begin();
    if (S.walk) {   /* over the stage: nothing of it shows, as on a page of its own */
        const CkColor black = { 0.0f, 0.0f, 0.0f, 1.0f };
        ck_rect(-240.0f, -40.0f, 880.0f, 520.0f, black);
    }
    ck_background();
    if (S.page != CP_TURN && S.page != CP_CHAMPION) {
        ck_screen(title(0));
    }
    if (ck_t >= 12) {
        if (S.window == W_NONE || S.page != CP_SETUP) {
            switch (S.page) {
            case CP_SETUP: setup_draw(); break;
            case CP_FIGHTER: fighter_draw(); break;
            case CP_COSTUME: costume_draw(); break;
            case CP_VOTE: vote_draw(); break;
            case CP_TURN: turn_draw(); break;
            case CP_RESULT: result_draw(); break;
            case CP_CHAMPION: champion_draw(); break;
            default: break;
            }
        } else if (S.window == W_EVENTS) {
            events_draw();
        } else if (S.window == W_PRESETS) {
            presets_draw();
        } else if (S.window == W_ARENAS) {
            arenas_draw();
        } else {
            pool_draw();
        }
        hints();
    }
    ck_end();
}

static int called_off(void);

/* The host's menu over the stage the others move about on, on the host's PC alone. */
enum { MENU_ORDER = 30 };
static void menu_draw(HSD_GObj* gobj, intptr_t pass)
{
    if (S.shown && mu_contest_net_here(host())) {
        scene_draw(gobj, pass);
    }
}

static void scene_step(HSD_GObj* gobj)
{
    (void) gobj;
    ck_t++;
    if (ck_t < 12 || S.leaving) {
        return;
    }
    if (S.no_parts || mu_contest_net_lost()) {
        S.leaving = 1;
        mu_contest_leave();
        return;
    }
    S.t++;
    if (S.page == CP_WHEEL || S.page == CP_WAIT) {   /* on the stage everyone moves about on */
        change(S.page, 1);
        return;
    }
    read_keys();
    if (called_off()) {
        return;
    }
    switch (S.page) {
    case CP_SETUP: setup_keys(); break;
    case CP_FIGHTER: fighter_keys(); break;
    case CP_COSTUME: costume_keys(); break;
    case CP_VOTE: vote_keys(); break;
    case CP_TURN: turn_keys(); break;
    case CP_RESULT: result_keys(); break;
    default: champion_keys(); break;
    }
}

/* ---- the stage's page (mu_contest_stage.c): behind the fighters ---- */

static void ledge_draw(f32 x0, f32 x1, f32 y, f32 h)
{
    const CkColor edge = { 0.64f, 0.62f, 0.72f, 1.0f };
    ck_rect(x0 + 2.0f, y + 1.0f, x1 - 2.0f, y + h - 1.0f, dark(0.05f, 0.05f, 0.1f, 0.92f));
    ck_outline(x0 - 3.0f, y - 2.0f, x1 + 3.0f, y + h + 2.0f, h / 2 + 1.0f, edge);
}

/* What the host has set so far, for those who wait. */
static void settings_draw(void)
{
    char all[128];
    strcpy(all, row_value(ROW_PICK));
    strcat(all, "  /  ");
    strcat(all, row_value(ROW_LENGTH));
    strcat(all, "  /  ");
    strcat(all, row_value(ROW_TRIES));
    strcat(all, mu_ct_set.tries > 1 ? " tries  /  " : " try  /  ");
    strcat(all, row_value(ROW_ORDER));
    sprintf(line_, "  /  %d can come up", mu_contest_count_bits(open_events()));
    strcat(all, line_);
    strcat(all, mu_ct_set.same != MU_CONTEST_OWN ? "  /  Same fighter" : "");
    strcat(all, mu_ct_set.doubles ? "  /  Doubles" : "");
    ck_text(all, 60.0f, 97.0f, 520.0f, 1, 0.46f, 0.5f, ck_grey);
}

void mu_contest_stage_draw(void)
{
    int k, who[N];
    const int wheel = S.page == CP_WHEEL, n = on_stage(who, wheel);
    ck_background();
    ck_screen(title(1));
    if (!wheel) {
        settings_draw();
    }
    ledge_draw(104.0f, 536.0f, 356.0f, 16.0f);
    ledge_draw(122.0f, 242.0f, 288.0f, 11.0f);
    ledge_draw(398.0f, 518.0f, 288.0f, 11.0f);
    if (wheel) {
        wheel_draw();
    } else {
        ledge_draw(260.0f, 380.0f, 220.0f, 11.0f);
    }
    for (k = 0; k < n; k++) {
        const f32 x = wheel ? 140.0f + k * 104.0f : 170.0f + k * 124.0f;
        icon(who[k], x, 392.0f, 24.0f);
        ck_text(name_of(who[k]), x + 16.0f, 392.0f, 50.0f, 0, 0.48f, 0.52f, ck_port[who[k]]);
        if (!wheel) {
            sprintf(line_, "%d", mu_ct_broke[who[k]]);
            ck_text(line_, x + 66.0f, 392.0f, 30.0f, 0, 0.6f, 0.64f, ck_white);
        }
    }
}

/* A player left (mu_contest.c), between turns. */
void mu_contest_page_gone(void)
{
    int who[N];
    const int n = here(who);
    if (S.leaving) {
        return;
    }
    if (n < 2) {
        if (S.page == CP_CHAMPION) {
            return;
        }
        if (mu_contest_on() && mu_ct.round > 0) {
            go(mu_contest_end());
        } else {
            S.leaving = 1;
            mu_contest_leave();
        }
    } else if (S.page == CP_TURN) {
        go(mu_contest_turn(&mu_ct) >= 0 ? CP_TURN : mu_contest_event_done());
    }
}

/* What the pages have come to, for the PCs to compare. */
unsigned int mu_contest_page_sum(unsigned int sum)
{
    int i;
#define ADD(v) sum = (sum ^ (unsigned int) (v)) * 0x01000193u
    ADD(S.page << 16 | S.leaving);
    ADD(S.t);
    ADD(S.row << 16 | S.window << 8 | S.col << 4 | S.line);
    ADD(S.same);
    ADD(S.casts << 8 | (S.pick & 0xFF));
    for (i = 0; i < N; i++) {
        ADD(S.spot[i] << 24 | (S.wish[i] & 0xFF) << 16 | (S.votes[i] & 0xFF) << 8 | S.at[i] << 1 | S.ready[i]);
    }
#undef ADD
    return sum;
}

/* L+R+A+START, held by the host: the contest ends here, with the points as they are. */
static int called_off(void)
{
    enum { ALL = HSD_PAD_L | HSD_PAD_R | HSD_PAD_A | HSD_PAD_START };
    if (S.page == CP_SETUP || S.page == CP_CHAMPION || !mu_contest_on() ||
        (HSD_PadCopyStatus[mu_ct_player[host()].port & 3].button & ALL) != ALL) {
        return 0;
    }
    sfxBack();
    if (mu_ct.round > 1 || S.page == CP_RESULT) {
        go(mu_contest_end());
    } else {
        S.leaving = 1;
        mu_contest_leave();
    }
    return 1;
}

int mu_contest_stage_open(int wheel)
{
    memset(&S, 0, sizeof S);
    S.page = wheel ? CP_WHEEL : mu_ct_page;
    S.walk = 1;
    S.fighters = mu_ct_wheel_fighter >= 0;
    ck_open(0);   /* (without the parts nothing is drawn, and the wheel stops all the same) */
    if (wheel) {
        wheel_make();
    } else if (S.page == CP_SETUP) {   /* online: the host's menu is over it, on the host's PC */
        HSD_GObj* gobj = GObj_Create(0x13, 0x14, 0);
        GObj_SetupGXLinkMax(gobj, menu_draw, MENU_ORDER);
    }
    return 1;
}

void mu_contest_stage_step(void)
{
    ck_t++;
    if (S.leaving) {
        return;
    }
    if (mu_contest_net_lost()) {
        S.leaving = 1;
        mu_contest_leave();
        return;
    }
    S.t++;
    if (S.page == CP_WHEEL) {
        wheel_step();
    } else if (S.page == CP_SETUP) {
        if (!S.shown) {
            if (mu_contest_net_settled(&mu_ct_set)) {
                S.shown = 1;
                go(CP_SETUP);
            }
            return;
        }
        read_keys();
        setup_keys();
    }
}

void mu_contest_stage_close(void)
{
    ck_close();
    S.walk = 0;
}

void mu_contest_scene_enter(void* data)
{
    HSD_GObj* gobj;
    (void) data;
    lbAudioAx_80026F2C(0x12);   /* the menus' sounds, as Tournament's first page loads them */
    lbAudioAx_8002702C(2, 8);
    lbAudioAx_80027168();
    lbAudioAx_80027648();
    memset(&S, 0, sizeof S);
    if (ck_open(1)) {
        go(mu_ct_page);
    } else {
        S.no_parts = 1;
    }
    gobj = GObj_Create(0x13, 0x14, 0);
    HSD_GObj_SetupProc(gobj, scene_step, 0);
    GObj_SetupGXLinkMax(gobj, scene_draw, 9);
    lbAudioAx_80023F28(gmMainLib_8015ECB0());   /* the menus' song */
    mu_contest_net_scene(1);
}

void mu_contest_scene_frame(void) {}

void mu_contest_scene_exit(void* data)
{
    (void) data;
    ck_close();
}
