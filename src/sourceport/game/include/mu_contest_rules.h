#ifndef MU_CONTEST_RULES_H
#define MU_CONTEST_RULES_H
/* The contest (working name Stadium; docs/stadium-mode-2026-12-22.md), of single-player modes in turns and of matches
 * everyone plays at once: which events can come up, the vote and the draw, whose turn it is, and the points. Plain C with nothing of the game's in it: shim/mu_contest.c
 * plays the turns. Every choice made at random comes from the contest's own seed, so in a room every PC draws the same.
 *
 *   mu_contest_start(&c, &settings, present, fighters, seed);
 *   while (mu_contest_next(&c)) {                    the next event: c.event, or the vote's c.list (then _voted)
 *       while ((who = mu_contest_turn(&c)) >= 0)     whose turn it is
 *           mu_contest_scored(&c, value, finished);  what they made of it (a match: mu_contest_played, everyone's)
 *       mu_contest_settle(&c);                       the points
 *   }
 *   mu_contest_rank(&c, order);
 */

enum {
    MU_CE_HOME_RUN,
    MU_CE_TARGETS,
    MU_CE_10MAN,
    MU_CE_100MAN,
    MU_CE_3MIN,
    MU_CE_15MIN,
    MU_CE_ENDLESS,
    MU_CE_CRUEL,
    MU_CE_EGGS,   /* from here on: Training CE's */
    MU_CE_SLALOM,
    MU_CE_SHINED_BLIND,
    MU_CE_REACTION,
    MU_CE_UNDER_FIRE,
    MU_CE_LCANCEL,
    MU_CE_LEDGEDASH,
    MU_CE_WAVEDASH,
    MU_CE_COMBO,
    MU_CE_SDI,
    MU_CE_LEDGETECH,
    MU_CE_TECH_COUNTER,
    MU_CE_LASER_LAND,
    MU_CE_PHILLIP,   /* a match against Phillip's AI */
    MU_CE_FREE_FOR_ALL,   /* from here on: one match, everyone in it */
    MU_CE_DOUBLES,
    MU_CE_WAR,
    MU_CE_TAG,
    MU_CE_KNOCKBACK,
    MU_CE_TENNIS,
    MU_CE_VOLLEYBALL,   /* from here on: on courts of their own */
    MU_CE_SMASHKETBALL,
    MU_CE_SOCCER,
    MU_CE_EVENTS
};
enum { MU_CONTEST_PLAYOFFS = 3 };   /* deciding events at most: then the lower port has it */
enum { MU_CONTEST_PLAYERS = 4, MU_CONTEST_BALLOT = 4, MU_CONTEST_TRIES = 3, MU_CONTEST_STAGES = 25 };
enum { MU_CONTEST_VOTE, MU_CONTEST_RANDOM };          /* events picked by */
enum { MU_CONTEST_LEADER_LAST, MU_CONTEST_BY_PORT };  /* turn order */
enum { MU_CONTEST_OWN, MU_CONTEST_SAME_VOTE, MU_CONTEST_SAME_RANDOM };   /* same fighter */
#define MU_CONTEST_ALL_EVENTS ((1u << MU_CE_EVENTS) - 1)
/* On at first: all but the three that take too long to wait for. */
#define MU_CONTEST_DEFAULT_EVENTS \
    (MU_CONTEST_ALL_EVENTS & ~(1u << MU_CE_100MAN | 1u << MU_CE_15MIN | 1u << MU_CE_ENDLESS))
#define MU_CONTEST_ALL_POOL ((1u << MU_CONTEST_STAGES) - 1)
/* The stages of a match, against Phillip or each other, by their place on the stage select (mnStageSel_803F06D0): the legal ones at
 * first - Yoshi's Story, Fountain of Dreams, Pokemon Stadium, Battlefield, Final Destination, Dream Land N64. */
#define MU_CONTEST_ARENAS 29
#define MU_CONTEST_ALL_ARENAS ((1u << MU_CONTEST_ARENAS) - 1)
#define MU_CONTEST_LEGAL_ARENAS (1u << 6 | 1u << 8 | 1u << 18 | 1u << 24 | 1u << 25 | 1u << 26)
/* Phillip's presets by the host's order (phillip_models.cpp presets()): Auto, the eight levels, Basic, the pros. The levels
 * are off at first: each is one large file. */
#define MU_CONTEST_LEVELS 0x1FEu
#define MU_CONTEST_DEFAULT_PRESETS (0xFFFFFFFFu & ~MU_CONTEST_LEVELS)

typedef struct MuContestSettings {
    int pick;             /* MU_CONTEST_VOTE, _RANDOM */
    int length;           /* events; 0: every one that is on */
    int tries;            /* 1 to 3, the best counts */
    int order;            /* MU_CONTEST_LEADER_LAST, _BY_PORT */
    int same;             /* MU_CONTEST_OWN, _SAME_VOTE, _SAME_RANDOM */
    int doubles;          /* with four players, every match but Free for All is two against two */
    unsigned int events;  /* bit: MU_CE_* is on */
    unsigned int stages;  /* bit: this target stage can come up (never none) */
    unsigned int fighters;/* bit: this fighter can be drawn by _SAME_RANDOM (never none) */
    unsigned int presets; /* bit: this preset of Phillip's can come up (never none of preset_count) */
    unsigned int arenas;  /* bit: this stage can come up in a match (never none) */
    int preset_count;     /* how many this host has; 0: he can't come up */
    unsigned int no_court;   /* bit: this PC lacks the event's court, so it can't come up */
} MuContestSettings;

typedef struct MuContestScore {
    int have;       /* they played it */
    int finished;   /* where time is the score: all ten targets, every opponent */
    int value;      /* frames when finished or where frames are the score, else the count */
} MuContestScore;

typedef struct MuContest {
    MuContestSettings set;
    unsigned int seed;
    unsigned int played;     /* bit: this event was */
    unsigned int only_fast;  /* everyone is Fox or Falco: the events made for those two can come up */
    int present[MU_CONTEST_PLAYERS];
    int round;               /* events begun */
    int event;               /* MU_CE_*, -1: the vote is open */
    int stage;               /* the target stage, by its place in the pool; -1 */
    int preset;              /* Phillip's, by its number; -1 */
    unsigned int foe;        /* and what his fighter is drawn by, when the preset has several */
    int arena;               /* the stage of the event's matches, by its place; -1 */
    int side[MU_CONTEST_PLAYERS];   /* a match of two sides: 0 or 1 */
    int list[MU_CONTEST_BALLOT];
    int listed;
    int turns[MU_CONTEST_PLAYERS];
    int turn_count, at, tries_left;
    MuContestScore best[MU_CONTEST_PLAYERS];
    int gained[MU_CONTEST_PLAYERS];   /* by the last event */
    int total[MU_CONTEST_PLAYERS];
    int wins[MU_CONTEST_PLAYERS];
    int playoffs;                     /* how many of those there were */
    int deciding;                     /* the event is a deciding one, among the players level at the top */
} MuContest;

static inline int mu_contest_fox_falco_only(int event)
{
    return event == MU_CE_SHINED_BLIND || event == MU_CE_TECH_COUNTER || event == MU_CE_LASER_LAND;
}

/* The score is a time once it is finished, and before that a count. */
static inline int mu_contest_timed(int event)
{
    return event == MU_CE_TARGETS || event == MU_CE_10MAN || event == MU_CE_100MAN;
}

/* One match with everyone in it, not turns. */
static inline int mu_contest_together(int event)
{
    return event >= MU_CE_FREE_FOR_ALL && event < MU_CE_EVENTS;
}

/* On a court of its own, not one of the stages. */
static inline int mu_contest_court(int event)
{
    return event >= MU_CE_VOLLEYBALL && event < MU_CE_EVENTS;
}

static inline int mu_contest_enough(int event, int players)
{
    return players >= (event == MU_CE_DOUBLES ? 4 : 2);
}

/* A match is played once, however many tries the other events have. */
static inline int mu_contest_tries(const MuContest* c)
{
    return c->event >= MU_CE_PHILLIP ? 1 : c->set.tries;
}

/* A match against Phillip as a score. Finished is a win: whoever kept more stocks, then took less damage on the last one.
 * A loss: whoever took more of his stocks, then did more damage to the next. */
static inline int mu_contest_match_score(int stocks, int percent, int his_stocks, int his_percent, int start, int* won)
{
    const int mine = percent > 999 ? 999 : percent, his = his_percent > 999 ? 999 : his_percent;
    *won = stocks > his_stocks || (stocks == his_stocks && percent < his_percent);
    return *won ? stocks * 1000 + 999 - mine : (start - his_stocks) * 1000 + his;
}

/* A match everyone is in. Finished is still in it at the end: more stocks (a side's together), then less damage. Out of it:
 * whoever lasted longer. */
static inline int mu_contest_group_score(int stocks, int percent, int out_at, int* standing)
{
    *standing = stocks > 0;
    return *standing ? stocks * 1000 + 999 - (percent > 999 ? 999 : percent) : out_at;
}

/* 1 when `a` beats `b` in `event`. Having played beats not having. */
static inline int mu_contest_beats(int event, const MuContestScore* a, const MuContestScore* b)
{
    if (!a->have || !b->have) {
        return a->have && !b->have;
    }
    if (mu_contest_timed(event)) {
        if (a->finished != b->finished) {
            return a->finished;
        }
        return a->finished ? a->value < b->value : a->value > b->value;
    }
    if (event >= MU_CE_PHILLIP && a->finished != b->finished) {
        return a->finished;
    }
    return event == MU_CE_REACTION ? a->value < b->value : a->value > b->value;
}

/* 0 to n - 1 */
static inline int mu_contest_random(MuContest* c, int n)
{
    unsigned int x = c->seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c->seed = x;
    return n > 1 ? (int) ((x >> 8) % (unsigned int) n) : 0;
}

static inline int mu_contest_count_bits(unsigned int bits)
{
    int n = 0;
    for (; bits != 0; bits &= bits - 1) {
        n++;
    }
    return n;
}

/* The n-th bit that is on. */
static inline int mu_contest_nth_bit(unsigned int bits, int n)
{
    int i;
    for (i = 0; i < 32; i++) {
        if ((bits >> i & 1) && n-- == 0) {
            return i;
        }
    }
    return -1;
}

/* The presets that can come up. */
static inline unsigned int mu_contest_presets(const MuContestSettings* set)
{
    const unsigned int all = set->preset_count >= 32 ? 0xFFFFFFFFu : (1u << set->preset_count) - 1;
    return (set->presets & all) != 0 ? set->presets & all : all;
}

/* The events that are on and that so many players, with their fighters, can play. */
static inline unsigned int mu_contest_open(const MuContestSettings* set, int only_fast, int players)
{
    unsigned int open = set->events & MU_CONTEST_ALL_EVENTS;
    if (!only_fast) {
        open &= ~(1u << MU_CE_SHINED_BLIND | 1u << MU_CE_TECH_COUNTER | 1u << MU_CE_LASER_LAND);
    }
    if (set->preset_count <= 0) {
        open &= ~(1u << MU_CE_PHILLIP);
    }
    if (!mu_contest_enough(MU_CE_DOUBLES, players)) {
        open &= ~(1u << MU_CE_DOUBLES);
    }
    return open & ~set->no_court;
}

static inline int mu_contest_here(const MuContest* c)
{
    int i, n = 0;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        n += c->present[i];
    }
    return n;
}

/* How many events the contest will have. (One played before somebody left counts, playable now or not.) */
static inline int mu_contest_rounds(const MuContest* c)
{
    const int open = mu_contest_count_bits(mu_contest_open(&c->set, c->only_fast, mu_contest_here(c)) | c->played);
    return c->set.length > 0 && c->set.length < open ? c->set.length : open;
}

static inline MuContestSettings mu_contest_defaults(void)
{
    MuContestSettings s;
    s.pick = MU_CONTEST_VOTE;
    s.length = 5;
    s.tries = 1;
    s.order = MU_CONTEST_LEADER_LAST;
    s.same = MU_CONTEST_OWN;
    s.doubles = 0;
    s.events = MU_CONTEST_DEFAULT_EVENTS;
    s.stages = MU_CONTEST_ALL_POOL;
    s.fighters = MU_CONTEST_ALL_POOL;
    s.presets = MU_CONTEST_DEFAULT_PRESETS;
    s.arenas = MU_CONTEST_LEGAL_ARENAS;
    s.preset_count = 0;
    s.no_court = 0;
    return s;
}

/* only_fast: every player is Fox or Falco. How many events there will be; 0: nothing that is on can be played. */
static inline int mu_contest_start(MuContest* c, const MuContestSettings* set, const int* present, int only_fast,
                                   unsigned int seed)
{
    static const MuContest none = { { 0 } };
    int i;
    *c = none;
    c->set = *set;
    if (c->set.tries < 1) {
        c->set.tries = 1;
    }
    if (c->set.tries > MU_CONTEST_TRIES) {
        c->set.tries = MU_CONTEST_TRIES;
    }
    if ((c->set.stages & MU_CONTEST_ALL_POOL) == 0) {
        c->set.stages = MU_CONTEST_ALL_POOL;
    }
    c->only_fast = only_fast != 0;
    c->seed = seed != 0 ? seed : 0x9E3779B9u;   /* (nought would stay nought) */
    c->event = c->stage = c->preset = c->arena = -1;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        c->present[i] = present[i] != 0;
    }
    return mu_contest_rounds(c);
}

static inline int mu_contest_enters(const MuContest* c, int player)
{
    int i;
    for (i = 0; i < c->turn_count; i++) {
        if (c->turns[i] == player) {
            return c->present[player];
        }
    }
    return 0;
}

/* The players of the event on who are still here. */
static inline int mu_contest_entrants(const MuContest* c)
{
    int i, n = 0;
    for (i = 0; i < c->turn_count; i++) {
        n += c->present[c->turns[i]];
    }
    return n;
}

/* The event on is played by two sides: always so, or by the Doubles setting, which needs four in it. */
static inline int mu_contest_sided(const MuContest* c)
{
    return c->event == MU_CE_DOUBLES || mu_contest_court(c->event) ||
           (c->set.doubles && mu_contest_together(c->event) && c->event != MU_CE_FREE_FOR_ALL &&
            mu_contest_entrants(c) == MU_CONTEST_PLAYERS);
}

/* The two sides, evened out by the points so far: the first and the last against the two between; of three, the first
 * against the others. Level ones are drawn. */
static inline void mu_contest_deal(MuContest* c)
{
    int order[MU_CONTEST_PLAYERS], i, k, n = 0;
    for (i = 0; i < c->turn_count; i++) {
        if (c->present[c->turns[i]]) {
            order[n++] = c->turns[i];
        }
    }
    for (i = n - 1; i > 0; i--) {
        const int o = order[k = mu_contest_random(c, i + 1)];
        order[k] = order[i];
        order[i] = o;
    }
    for (i = 1; i < n; i++) {
        const int o = order[i];
        for (k = i; k > 0 && c->total[order[k - 1]] < c->total[o]; k--) {
            order[k] = order[k - 1];
        }
        order[k] = o;
    }
    for (i = 0; i < n; i++) {
        c->side[order[i]] = i == 1 || i == 2;
    }
}

/* The event is settled on: its stage, and who plays when. */
static inline void mu_contest_set_event(MuContest* c, int event)
{
    static const MuContestScore none = { 0, 0, 0 };
    int i, k;
    c->event = event;
    c->played |= 1u << event;
    c->stage = c->preset = c->arena = -1;
    if (event == MU_CE_PHILLIP) {
        unsigned int pool = mu_contest_presets(&c->set);
        c->preset = mu_contest_nth_bit(pool, mu_contest_random(c, mu_contest_count_bits(pool)));
        c->foe = (unsigned int) mu_contest_random(c, 0x7FFF);
    }
    if (event >= MU_CE_PHILLIP && !mu_contest_court(event)) {
        unsigned int pool = c->set.arenas & MU_CONTEST_ALL_ARENAS;
        pool = pool != 0 ? pool : MU_CONTEST_ALL_ARENAS;
        c->arena = mu_contest_nth_bit(pool, mu_contest_random(c, mu_contest_count_bits(pool)));
    }
    if (event == MU_CE_TARGETS) {
        const unsigned int pool = c->set.stages & MU_CONTEST_ALL_POOL;
        c->stage = mu_contest_nth_bit(pool, mu_contest_random(c, mu_contest_count_bits(pool)));
    }
    c->turn_count = 0;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        c->best[i] = none;
        c->gained[i] = 0;
        if (!c->present[i] || (c->deciding && !(c->deciding >> i & 1))) {
            continue;
        }
        for (k = c->turn_count++; k > 0; k--) {   /* the fewest points first; level: by port */
            if (c->set.order != MU_CONTEST_LEADER_LAST || c->total[c->turns[k - 1]] <= c->total[i]) {
                break;
            }
            c->turns[k] = c->turns[k - 1];
        }
        c->turns[k] = i;
    }
    c->at = 0;
    c->tries_left = mu_contest_tries(c);
    if (mu_contest_sided(c)) {
        mu_contest_deal(c);
    }
    if (mu_contest_together(event) && !mu_contest_enough(event, mu_contest_entrants(c))) {
        c->at = c->turn_count;   /* somebody left during the vote */
    }
}

/* On to the next event. 0: the contest is over. When it is voted on, c->event is -1 and c->list has what to vote
 * between. A tie at the top after the last one, wins the same too, is played off with one event more. */
static inline int mu_contest_next(MuContest* c)
{
    unsigned int left = mu_contest_open(&c->set, c->only_fast, mu_contest_here(c)) & ~c->played;
    int i;
    c->deciding = 0;
    if (mu_contest_here(c) < 2) {
        return 0;
    }
    if (c->round >= mu_contest_rounds(c)) {
        int top = -1, level = 0;
        for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
            if (!c->present[i]) {
                continue;
            }
            if (top < 0 || c->total[i] > c->total[top] || (c->total[i] == c->total[top] && c->wins[i] > c->wins[top])) {
                top = i;
                level = 0;
            }
            if (c->total[i] == c->total[top] && c->wins[i] == c->wins[top]) {
                level |= 1 << i;
            }
        }
        if (mu_contest_count_bits(level) < 2 || c->playoffs >= MU_CONTEST_PLAYOFFS) {
            return 0;
        }
        c->playoffs++;
        c->deciding = level;
        i = mu_contest_count_bits(level);   /* only they play it */
        left &= mu_contest_open(&c->set, c->only_fast, i);
        if (left == 0) {   /* every one was played: any again */
            left = mu_contest_open(&c->set, c->only_fast, i);
        }
    }
    if (left == 0) {
        return 0;
    }
    c->round++;
    if (c->set.pick == MU_CONTEST_RANDOM || c->deciding || mu_contest_count_bits(left) == 1) {
        c->listed = 0;
        mu_contest_set_event(c, mu_contest_nth_bit(left, mu_contest_random(c, mu_contest_count_bits(left))));
        return 1;
    }
    while (mu_contest_count_bits(left) > MU_CONTEST_BALLOT) {
        left &= ~(1u << mu_contest_nth_bit(left, mu_contest_random(c, mu_contest_count_bits(left))));
    }
    c->listed = mu_contest_count_bits(left);
    for (i = 0; i < c->listed; i++) {
        c->list[i] = mu_contest_nth_bit(left, i);
    }
    c->event = -1;
    return 1;
}

/* The vote is over: votes[player] is a place in c->list, or -1. The most votes; level ones are drawn. */
static inline void mu_contest_voted(MuContest* c, const int* votes)
{
    int count[MU_CONTEST_BALLOT] = { 0 };
    unsigned int top = 0;
    int most = 0, i;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        if (c->present[i] && votes[i] >= 0 && votes[i] < c->listed) {
            count[votes[i]]++;
        }
    }
    for (i = 0; i < c->listed; i++) {
        if (count[i] > most) {
            most = count[i];
            top = 0;
        }
        if (count[i] == most) {
            top |= 1u << i;
        }
    }
    mu_contest_set_event(c, c->list[mu_contest_nth_bit(top, mu_contest_random(c, mu_contest_count_bits(top)))]);
}

/* Whose turn it is; -1: everyone has played. (Who left is passed over.) */
static inline int mu_contest_turn(MuContest* c)
{
    while (c->at < c->turn_count && !c->present[c->turns[c->at]]) {
        c->at++;
        c->tries_left = mu_contest_tries(c);
    }
    return c->at < c->turn_count ? c->turns[c->at] : -1;
}

/* The player whose turn it is played one try. 1 when it is their best so far. */
static inline int mu_contest_scored(MuContest* c, int value, int finished)
{
    const int who = mu_contest_turn(c);
    MuContestScore s;
    int better;
    if (who < 0) {
        return 0;
    }
    s.have = 1;
    s.finished = finished != 0;
    s.value = value;
    better = mu_contest_beats(c->event, &s, &c->best[who]);
    if (better) {
        c->best[who] = s;
    }
    if (--c->tries_left <= 0) {
        c->at++;
        c->tries_left = mu_contest_tries(c);
    }
    return better;
}

/* A match everyone was in is over: `made` by player. */
static inline void mu_contest_played(MuContest* c, const MuContestScore* made)
{
    int i;
    for (i = 0; i < c->turn_count; i++) {
        if (c->present[c->turns[i]]) {
            c->best[c->turns[i]] = made[c->turns[i]];
        }
    }
    c->at = c->turn_count;
}

/* A player is gone: nothing more for them, and nobody gets a point for beating them from now on. A match still to be played
 * gets new sides, or isn't played when too few are left for it. */
static inline void mu_contest_left(MuContest* c, int player)
{
    static const MuContestScore none = { 0, 0, 0 };
    if (player >= 0 && player < MU_CONTEST_PLAYERS && c->present[player]) {
        const int turn = mu_contest_turn(c);
        c->present[player] = 0;
        c->best[player] = none;
        if (turn == player) {
            c->tries_left = mu_contest_tries(c);
        }
        if (turn >= 0 && mu_contest_together(c->event)) {
            if (!mu_contest_enough(c->event, mu_contest_entrants(c))) {
                c->at = c->turn_count;
            } else if (mu_contest_sided(c)) {
                mu_contest_deal(c);
            }
        }
    }
}

/* Everyone has played: a point for each player beaten, and the event to whoever nobody beat (all of them, when level). */
static inline void mu_contest_settle(MuContest* c)
{
    int i, k;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        int beaten = 0;
        c->gained[i] = 0;
        if (!c->present[i] || !c->best[i].have) {
            continue;
        }
        for (k = 0; k < MU_CONTEST_PLAYERS; k++) {
            if (k != i && c->present[k] && c->best[k].have) {
                c->gained[i] += mu_contest_beats(c->event, &c->best[i], &c->best[k]);
                beaten |= mu_contest_beats(c->event, &c->best[k], &c->best[i]);
            }
        }
        c->total[i] += c->gained[i];
        c->wins[i] += !beaten;
    }
}

/* The players in the contest, best first. How many. */
static inline int mu_contest_rank(const MuContest* c, int* out)
{
    int i, k, n = 0;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        if (!c->present[i]) {
            continue;
        }
        for (k = n++; k > 0; k--) {
            const int o = out[k - 1];
            if (c->total[o] > c->total[i] || (c->total[o] == c->total[i] && c->wins[o] >= c->wins[i])) {
                break;
            }
            out[k] = o;
        }
        out[k] = i;
    }
    return n;
}

/* The one fighter for everyone, by its place in the pool: `votes` by player (-1 none) or, without votes, drawn from
 * those left on. Only a fighter that something that is on can be played with. fast: the bits of Fox and Falco. */
static inline int mu_contest_same_fighter(MuContest* c, const int* votes, unsigned int fast)
{
    const int slow_ones = mu_contest_open(&c->set, 0, mu_contest_here(c)) != 0;
    unsigned int can = slow_ones ? MU_CONTEST_ALL_POOL : fast;
    int i, k, most = 0;
    unsigned int top = 0;
    if (votes == 0) {
        top = can & c->set.fighters;
    } else {
        for (i = 0; i < MU_CONTEST_STAGES; i++) {
            int n = 0;
            if (!(can >> i & 1)) {
                continue;
            }
            for (k = 0; k < MU_CONTEST_PLAYERS; k++) {
                n += c->present[k] && votes[k] == i;
            }
            if (n > most) {
                most = n;
                top = 0;
            }
            if (n == most) {
                top |= 1u << i;
            }
        }
    }
    return top == 0 ? -1 : mu_contest_nth_bit(top, mu_contest_random(c, mu_contest_count_bits(top)));
}

#endif
