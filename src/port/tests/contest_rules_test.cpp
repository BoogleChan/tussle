// The contest's rules (src/sourceport/game/include/mu_contest_rules.h; docs/stadium-mode-2026-12-22.md).
//   g++ -std=c++17 -Wall -Wextra -I src/sourceport/game/include src/port/tests/contest_rules_test.cpp -o contest_test && ./contest_test
#include <cstdio>
#include <cstdlib>
#include <set>
#include "mu_contest_rules.h"

static int failed;
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); failed++; } } while (0)

static MuContestScore score(int value, int finished = 0) { return MuContestScore{1, finished, value}; }
static bool beats(int event, MuContestScore a, MuContestScore b) { return mu_contest_beats(event, &a, &b); }

static void scores() {
    CHECK(beats(MU_CE_EGGS, score(5), score(4)) && !beats(MU_CE_EGGS, score(4), score(4)));
    CHECK(beats(MU_CE_REACTION, score(140), score(150)));
    CHECK(beats(MU_CE_TARGETS, score(900, 1), score(901, 1)));      // a time: the shorter
    CHECK(beats(MU_CE_TARGETS, score(9999, 1), score(9)));          // finished beats any count
    CHECK(beats(MU_CE_TARGETS, score(9), score(8)) && !beats(MU_CE_TARGETS, score(9), score(100, 1)));
    CHECK(beats(MU_CE_EGGS, score(0), MuContestScore{}) && !beats(MU_CE_EGGS, MuContestScore{}, score(0)));
    CHECK(beats(MU_CE_REACTION, score(9999), MuContestScore{}));
}

static void points() {
    const int four[4] = {1, 1, 1, 1};
    MuContestSettings s = mu_contest_defaults();
    s.pick = MU_CONTEST_RANDOM;
    s.events = 1u << MU_CE_EGGS | 1u << MU_CE_SLALOM;
    s.length = 0;
    s.tries = 2;
    MuContest c;
    CHECK(mu_contest_start(&c, &s, four, 0, 7) == 2);
    CHECK(mu_contest_next(&c) == 1);
    const int got[4][2] = {{3, 9}, {9, 1}, {4, 5}, {2, 0}};   // the best of two: 9, 9, 5, 2
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 2; k++) {
            CHECK(mu_contest_turn(&c) == i);
            CHECK(mu_contest_scored(&c, got[i][k], 0) == (k == 0 || got[i][1] > got[i][0]));
        }
    }
    CHECK(mu_contest_turn(&c) == -1);
    mu_contest_settle(&c);
    CHECK(c.gained[0] == 2 && c.gained[1] == 2 && c.gained[2] == 1 && c.gained[3] == 0);   // level ones beat neither
    CHECK(c.wins[0] == 1 && c.wins[1] == 1 && c.wins[2] == 0);
    CHECK(mu_contest_next(&c) == 1);
    CHECK(c.turns[0] == 3 && c.turns[1] == 2 && c.turns[2] == 0 && c.turns[3] == 1);   // the leaders last
    mu_contest_scored(&c, 1, 0);
    mu_contest_left(&c, 3);   // in the middle of their turn
    CHECK(mu_contest_turn(&c) == 2 && c.tries_left == 2);
    for (int i = 0; i < 6; i++) mu_contest_scored(&c, 5, 0);
    CHECK(mu_contest_turn(&c) == -1);
    mu_contest_settle(&c);
    CHECK(c.gained[0] == 0 && c.gained[1] == 0 && c.gained[2] == 0);
    CHECK(mu_contest_next(&c) == 1 && c.deciding == 3 && c.turn_count == 2);   // 0 and 1 are level at the top
    CHECK(mu_contest_turn(&c) == 0);
    mu_contest_scored(&c, 5, 0); mu_contest_scored(&c, 5, 0);
    mu_contest_scored(&c, 6, 0); mu_contest_scored(&c, 5, 0);
    mu_contest_settle(&c);
    CHECK(mu_contest_next(&c) == 0);
    int order[4];
    CHECK(mu_contest_rank(&c, order) == 3 && order[0] == 1 && order[1] == 0 && order[2] == 2);
}

static void votes() {
    const int three[4] = {1, 0, 1, 1};
    MuContestSettings s = mu_contest_defaults();
    MuContest c;
    std::set<int> drawn;
    for (unsigned seed = 1; seed < 300; seed++) {
        mu_contest_start(&c, &s, three, 0, seed);
        CHECK(mu_contest_next(&c) == 1 && c.event == -1 && c.listed == 4);
        std::set<int> list(c.list, c.list + 4);
        CHECK(list.size() == 4);
        const int two[4] = {2, 0, 2, 1};
        MuContest d = c;
        mu_contest_voted(&d, two);
        CHECK(d.event == d.list[2]);
        const int level[4] = {0, 3, 1, -1};   // player 1 isn't there: their vote is nothing
        d = c;
        mu_contest_voted(&d, level);
        CHECK(d.event == d.list[0] || d.event == d.list[1]);
        drawn.insert(d.event == d.list[0]);
        const int nobody[4] = {-1, -1, -1, -1};
        d = c;
        mu_contest_voted(&d, nobody);
        CHECK(list.count(d.event));
    }
    CHECK(drawn.size() == 2);
}

static void contests() {
    std::srand(1);
    std::set<int> seen, stages;
    for (int n = 0; n < 20000; n++) {
        MuContestSettings s = mu_contest_defaults();
        const int lengths[5] = {3, 5, 7, 10, 0};
        int present[4], fast = std::rand() % 4 == 0;
        s.pick = std::rand() % 2;
        s.length = lengths[std::rand() % 5];
        s.tries = 1 + std::rand() % 3;
        s.preset_count = 17;
        s.order = std::rand() % 2;
        s.doubles = std::rand() % 2;
        s.events = ((unsigned) std::rand() ^ (unsigned) std::rand() << 12 ^ (unsigned) std::rand() << 24) & MU_CONTEST_ALL_EVENTS;
        s.stages = (std::rand() ^ std::rand() << 12) & (std::rand() ^ std::rand() << 12) & MU_CONTEST_ALL_POOL;
        for (int& p : present) p = std::rand() % 4 != 0;
        MuContest a, b;
        const unsigned seed = std::rand();
        const int rounds = mu_contest_start(&a, &s, present, fast, seed);
        CHECK(rounds == mu_contest_start(&b, &s, present, fast, seed));
        std::set<int> played;
        int guard = 0;
        while (mu_contest_next(&a)) {
            CHECK(mu_contest_next(&b) == 1);
            if (++guard > 200) { CHECK(!"it ends"); break; }
            if (a.event < 0) {
                int vote[4];
                for (int& v : vote) v = std::rand() % 6 - 1;
                mu_contest_voted(&a, vote);
                mu_contest_voted(&b, vote);
            }
            CHECK(a.event == b.event && a.stage == b.stage);   // every PC the same
            CHECK(s.events >> a.event & 1);
            CHECK(fast || !mu_contest_fox_falco_only(a.event));
            CHECK(a.deciding || played.insert(a.event).second);   // none twice
            CHECK((a.event == MU_CE_TARGETS) == (a.stage >= 0));
            CHECK((a.event == MU_CE_PHILLIP) == (a.preset >= 0) && a.preset == b.preset && a.foe == b.foe);
            if (a.stage >= 0) { CHECK((s.stages == 0 || (s.stages >> a.stage & 1)) && a.stage < 25); stages.insert(a.stage); }
            seen.insert(a.event);
            int turns = 0;
            if (mu_contest_together(a.event)) {
                CHECK(a.event != MU_CE_DOUBLES || a.turn_count == 4);
                CHECK((mu_contest_court(a.event) != 0) == (a.arena < 0));
                for (int i = 0; i < 4; i++) CHECK(a.side[i] == b.side[i]);
                if (std::rand() % 50 == 0) { const int who = std::rand() % 4; mu_contest_left(&a, who); mu_contest_left(&b, who); }
                if (mu_contest_turn(&a) >= 0) {
                    MuContestScore made[4];
                    for (auto& m : made) m = score(std::rand() % 6, std::rand() % 2);
                    mu_contest_played(&a, made);
                    mu_contest_played(&b, made);
                }
                CHECK(mu_contest_turn(&a) == -1 && mu_contest_turn(&b) == -1);
            }
            while (mu_contest_turn(&a) >= 0) {
                CHECK(mu_contest_turn(&a) == mu_contest_turn(&b));
                const int value = std::rand() % 40, done = std::rand() % 2;
                mu_contest_scored(&a, value, done);
                mu_contest_scored(&b, value, done);
                if (std::rand() % 200 == 0) { const int who = std::rand() % 4; mu_contest_left(&a, who); mu_contest_left(&b, who); }
                turns++;
            }
            CHECK(turns <= 4 * a.set.tries);
            mu_contest_settle(&a);
            mu_contest_settle(&b);
        }
        CHECK(mu_contest_next(&b) == 0);
        // (Doubles can't come up any more once one of four has left)
        const bool fewer = (s.events >> MU_CE_DOUBLES & 1) && mu_contest_here(&a) < 4 && present[0] + present[1] + present[2] + present[3] == 4;
        if (mu_contest_here(&a) >= 2) CHECK((int) played.size() == rounds || (fewer && (int) played.size() == rounds - 1));
        int order[4];
        const int left = mu_contest_rank(&a, order);
        CHECK(left == mu_contest_here(&a));
        for (int i = 1; i < left; i++) CHECK(a.total[order[i - 1]] >= a.total[order[i]]);
        if (rounds && left >= 2) CHECK(a.total[order[0]] > a.total[order[1]] || a.wins[order[0]] > a.wins[order[1]] || a.playoffs == MU_CONTEST_PLAYOFFS ||
                                           a.set.events == 1u << MU_CE_DOUBLES);   // one champion (two sides can't settle it for two)
    }
    CHECK(seen.size() == MU_CE_EVENTS && stages.size() == 25);
}

static void same_fighter() {
    const int four[4] = {1, 1, 1, 1};
    const unsigned fast = 1u << 9 | 1u << 10;   // Falco and Fox in the pool's order
    MuContestSettings s = mu_contest_defaults();
    MuContest c;
    s.fighters = 1u << 3 | 1u << 9;
    std::set<int> drawn;
    for (unsigned seed = 1; seed < 200; seed++) { mu_contest_start(&c, &s, four, 0, seed); drawn.insert(mu_contest_same_fighter(&c, nullptr, fast)); }
    CHECK(drawn == (std::set<int>{3, 9}));
    const int vote[4] = {20, 4, 20, -1};
    CHECK(mu_contest_same_fighter(&c, vote, fast) == 20);
    s.events = 1u << MU_CE_LASER_LAND;
    mu_contest_start(&c, &s, four, 0, 5);
    CHECK(mu_contest_same_fighter(&c, nullptr, fast) == 9);
    const int away = mu_contest_same_fighter(&c, vote, fast);   // nobody voted for one that can
    CHECK(away == 9 || away == 10);
    c.set.fighters = 1u << 3;
    CHECK(mu_contest_same_fighter(&c, nullptr, fast) == -1);
}

static void phillip() {
    const int four[4] = {1, 1, 1, 1};
    MuContestSettings s = mu_contest_defaults();
    MuContest c;
    s.pick = MU_CONTEST_RANDOM;
    s.length = 0;
    s.tries = 3;
    s.events = 1u << MU_CE_PHILLIP;
    CHECK(mu_contest_start(&c, &s, four, 0, 1) == 0);   // a host without him
    s.preset_count = 17;
    std::set<int> drawn, arenas;
    for (unsigned seed = 1; seed < 400; seed++) {
        CHECK(mu_contest_start(&c, &s, four, 0, seed) == 1 && mu_contest_next(&c) == 1 && c.arena >= 0);
        arenas.insert(c.arena);
        drawn.insert(c.preset);
    }
    CHECK(drawn == (std::set<int>{0, 9, 10, 11, 12, 13, 14, 15, 16}));   // Auto, Basic and the pros
    CHECK(arenas == (std::set<int>{6, 8, 18, 24, 25, 26}));   // the legal stages
    s.presets = 1u << 20;   // none this host has: any
    CHECK(mu_contest_presets(&s) == 0x1FFFF);
    auto match = [](int st, int pc, int hs, int hp) { int won; int v = mu_contest_match_score(st, pc, hs, hp, 4, &won); return score(v, won); };
    const MuContestScore order[] = {match(4, 0, 0, 0), match(2, 30, 0, 0), match(2, 90, 0, 0), match(1, 1200, 0, 0), match(2, 80, 2, 90),
                                    match(0, 0, 1, 120), match(0, 0, 1, 20), match(0, 0, 3, 150), match(0, 0, 4, 0)};
    CHECK(order[0].finished && order[3].finished && order[4].finished && !order[5].finished);
    CHECK(beats(MU_CE_PHILLIP, order[3], order[5]) && !beats(MU_CE_PHILLIP, order[5], order[3]));   // any win beats any loss
    CHECK(beats(MU_CE_PHILLIP, order[0], order[1]) && beats(MU_CE_PHILLIP, order[1], order[2]) && beats(MU_CE_PHILLIP, order[2], order[3]));
    CHECK(beats(MU_CE_PHILLIP, order[5], order[6]) && beats(MU_CE_PHILLIP, order[6], order[7]) && beats(MU_CE_PHILLIP, order[7], order[8]));
    CHECK(!match(2, 50, 2, 50).finished && !match(1, 0, 2, 200).finished);
    mu_contest_start(&c, &s, four, 0, 3);
    mu_contest_next(&c);
    const int arena = c.arena;
    for (int i = 0; i < 4; i++) {   // one turn each, whatever the tries
        CHECK(mu_contest_turn(&c) == i && c.tries_left == 1);
        mu_contest_scored(&c, 1000 * i, 0);
    }
    CHECK(mu_contest_turn(&c) == -1 && c.arena == arena);   // on the same stage
    s.arenas = 1u << 28;
    mu_contest_start(&c, &s, four, 0, 3);
    CHECK(mu_contest_next(&c) == 1 && c.arena == 28);
}

static void matches() {
    const int four[4] = {1, 1, 1, 1}, three[4] = {1, 1, 0, 1};
    MuContestSettings s = mu_contest_defaults();
    MuContest c;
    s.pick = MU_CONTEST_RANDOM;
    s.length = 0;
    s.tries = 3;
    s.events = 1u << MU_CE_DOUBLES;
    CHECK(mu_contest_start(&c, &s, three, 0, 1) == 0 && mu_contest_start(&c, &s, four, 0, 1) == 1);   // four players or none
    s.events = 1u << MU_CE_VOLLEYBALL;
    s.no_court = 1u << MU_CE_VOLLEYBALL;
    CHECK(mu_contest_start(&c, &s, four, 0, 1) == 0);
    s.events |= 1u << MU_CE_SMASHKETBALL | 1u << MU_CE_SOCCER;
    s.no_court = 1u << MU_CE_VOLLEYBALL | 1u << MU_CE_SOCCER;   // one court there of the three
    CHECK(mu_contest_start(&c, &s, four, 0, 1) == 1 && mu_contest_next(&c) == 1 && c.event == MU_CE_SMASHKETBALL && c.arena == -1);
    s.no_court = 0;
    s.events = 1u << MU_CE_TENNIS;   // everyone for themselves, on a stage of the pool
    CHECK(mu_contest_start(&c, &s, three, 0, 1) == 1 && mu_contest_next(&c) == 1 && c.arena >= 0 && !mu_contest_sided(&c));
    mu_contest_left(&c, 1);
    CHECK(mu_contest_turn(&c) >= 0);   // it goes on without them
    s.events = 1u << MU_CE_KNOCKBACK;   // so is Random Knockback
    CHECK(mu_contest_start(&c, &s, three, 0, 1) == 1 && mu_contest_next(&c) == 1 && c.arena >= 0 && !mu_contest_sided(&c));
    for (int e : {MU_CE_VOLLEYBALL, MU_CE_SMASHKETBALL, MU_CE_SOCCER}) {
        s.events = 1u << e;
        mu_contest_start(&c, &s, four, 0, 7);
        CHECK(mu_contest_next(&c) == 1 && c.side[0] + c.side[1] + c.side[2] + c.side[3] == 2);
        CHECK(mu_contest_sided(&c) && mu_contest_together(e));
    }
    for (int e : {MU_CE_FREE_FOR_ALL, MU_CE_WAR, MU_CE_TAG, MU_CE_KNOCKBACK, MU_CE_TENNIS}) {   // the Doubles setting
        const int two_sides = e != MU_CE_FREE_FOR_ALL;
        s.events = 1u << e;
        s.doubles = 1;
        CHECK(mu_contest_start(&c, &s, three, 0, 7) == 1 && mu_contest_next(&c) == 1 && !mu_contest_sided(&c));   // four or none
        CHECK(mu_contest_start(&c, &s, four, 0, 7) == 1 && mu_contest_next(&c) == 1 && mu_contest_sided(&c) == two_sides);
        CHECK(c.side[0] + c.side[1] + c.side[2] + c.side[3] == 2 * two_sides);
        mu_contest_left(&c, 2);   // three left: everyone for themselves
        CHECK(mu_contest_turn(&c) >= 0 && !mu_contest_sided(&c));
        s.doubles = 0;
        CHECK(mu_contest_start(&c, &s, four, 0, 7) == 1 && mu_contest_next(&c) == 1 && !mu_contest_sided(&c));
    }
    s.events = 1u << MU_CE_EGGS;   // turns are nobody's side
    s.doubles = 1;
    CHECK(mu_contest_start(&c, &s, four, 0, 7) == 1 && mu_contest_next(&c) == 1 && !mu_contest_sided(&c));
    s.doubles = 0;
    CHECK(beats(MU_CE_SOCCER, score(3, 1), score(2)) && beats(MU_CE_TENNIS, score(8, 1), score(4)));
    CHECK(beats(MU_CE_TENNIS, score(7900 * 16 + 1), score(7899 * 16 + 3)));   // time up: how they stand, then the points
    std::set<int> pairs;
    for (unsigned seed = 1; seed < 200; seed++) {   // nobody has a point yet: the sides are drawn, two and two
        s.events = 1u << MU_CE_DOUBLES;
        CHECK(mu_contest_start(&c, &s, four, 0, seed) == 1 && mu_contest_next(&c) == 1 && c.arena >= 0 && c.tries_left == 1);
        CHECK(c.side[0] + c.side[1] + c.side[2] + c.side[3] == 2);
        for (int i = 1; i < 4; i++) if (c.side[i] == c.side[0]) pairs.insert(i);
        MuContest gone = c;
        mu_contest_left(&gone, 2);   // three can't play it: nobody scores
        CHECK(mu_contest_turn(&gone) == -1);
        mu_contest_settle(&gone);
        CHECK(gone.gained[0] + gone.gained[1] + gone.gained[3] == 0 && gone.wins[0] + gone.wins[1] + gone.wins[3] == 0);
        CHECK(mu_contest_next(&gone) == 0);
        const int wins[4] = {5, 1, 0, 3};   // the first and the last against the two between
        for (int i = 0; i < 4; i++) c.total[i] = wins[i];
        mu_contest_deal(&c);
        CHECK(c.side[0] == 0 && c.side[2] == 0 && c.side[1] == 1 && c.side[3] == 1);
        MuContestScore made[4] = {score(2050, 1), score(9000), score(2050, 1), score(9000)};
        mu_contest_played(&c, made);
        CHECK(mu_contest_turn(&c) == -1);
        mu_contest_settle(&c);
        CHECK(c.gained[0] == 2 && c.gained[2] == 2 && c.gained[1] == 0 && c.gained[3] == 0);
        s.events = 1u << MU_CE_VOLLEYBALL;
        mu_contest_start(&c, &s, three, 0, seed);
        c.total[3] = 2;
        CHECK(mu_contest_next(&c) == 1 && c.arena == -1 && c.side[3] == 0 && c.side[0] == 1 && c.side[1] == 1);   // the leader alone
        mu_contest_left(&c, 0);   // two left: one each side
        CHECK(mu_contest_turn(&c) >= 0 && c.side[3] != c.side[1]);
        mu_contest_left(&c, 1);
        CHECK(mu_contest_turn(&c) == -1);
    }
    CHECK(pairs.size() == 3);
    auto made = [](int stocks, int percent, int out_at) { int in; const int v = mu_contest_group_score(stocks, percent, out_at, &in); return score(v, in); };
    for (int e : {MU_CE_FREE_FOR_ALL, MU_CE_DOUBLES, MU_CE_WAR, MU_CE_TAG, MU_CE_KNOCKBACK}) {
        CHECK(beats(e, made(2, 300, 0), made(1, 0, 0)) && beats(e, made(2, 10, 0), made(2, 11, 0)));   // stocks, then damage
        CHECK(beats(e, made(1, 1500, 0), made(0, 0, 28800)) && !beats(e, made(0, 0, 28800), made(1, 1500, 0)));   // in it at the end
        CHECK(beats(e, made(0, 0, 900), made(0, 0, 899)) && !beats(e, made(0, 0, 900), made(0, 0, 900)));   // whoever lasted longer
    }
    CHECK(beats(MU_CE_VOLLEYBALL, score(11, 1), score(10)) && !beats(MU_CE_VOLLEYBALL, score(11, 1), score(11, 1)));
}

static void always_level() {
    const int two[4] = {1, 1, 0, 0};
    MuContestSettings s = mu_contest_defaults();
    MuContest c;
    int events = 0;
    mu_contest_start(&c, &s, two, 0, 11);
    c.set.pick = MU_CONTEST_RANDOM;
    for (; events < 50 && mu_contest_next(&c); events++) {
        while (mu_contest_turn(&c) >= 0) mu_contest_scored(&c, 0, 0);
        mu_contest_settle(&c);
    }
    CHECK(events == 5 + MU_CONTEST_PLAYOFFS);
}

int main() {
    always_level(); scores(); points(); votes(); contests(); same_fighter(); phillip(); matches();
    std::printf(failed ? "%d failed\n" : "contest rules: all passed\n", failed);
    return failed != 0;
}
