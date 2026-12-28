/* A lobby room's set on Slippi's ranked game setup screen (slippi-crt-recomp). The room's stage select scene
 * (mn/mnstagesel.c) shows Slippi's screen (mu_ranked_widgets.c, Melee Unlocked's port of slippi-ssbm-c's
 * Scenes/Ranked/GameSetup.c) instead of Melee's stage select while the room sets up a set's game with this player
 * in it. The room decides every step (port/runtime/online/lobby_authority.cpp, setStep): this game sends its own
 * step and applies each step the room has taken, in order, through the screen's own model
 * (mu_ranked_setup_model.c), which checks it again. Characters were chosen on the select: no colour or character
 * steps. When the last step is taken the room freezes the match, and the stage select's own lobby code starts it.
 * Design: docs/lobby-design-2026-12-18.md ("Sets").
 * SPDX-License-Identifier: GPL-3.0-or-later (the screen it drives is) */
#include <mu_native.h>
#include <mu_ranked_setup_model.h>
#include "mu_ranked_widgets.h"
#include <string.h>
#include <dolphin/os.h>
#include <melee/gm/gm_1A36.h>
#include <melee/lb/lbaudio_ax.h>

static MuRankedPolicy policy;
static MuRankedSet set;
static MuRankedSetupModel model;
static MuRankedSetupView view;
static MuRankedWidgets* widgets;
static MuMatchState names;
static int active;
static unsigned applied;      /* the room's steps applied to the model */
static int sent_step;         /* the step this player's choice went to the room for; -1 none */
static unsigned sent_at;      /* the model's frame count then: no answer in 3 s (refused), and it may go again */
static unsigned panic_step;   /* the step whose last-seconds sound played */
static unsigned game;         /* the set's game the model was built for */
static signed char seat_port[2];   /* each seat's room port played on this PC (MuLobbyInfo set_local_port); -1 none */

/* The seats this PC plays (a player and their guest may play each other here: each takes its own steps). */
static void local_seats(const MuLobbyInfo* info)
{
    unsigned k;
    model.local_seats = 0;
    for (k = 0; k < 2; k++) {
        seat_port[k] = info->set_local_port[k];
        if (seat_port[k] >= 0 && seat_port[k] < 6 && k != model.local_player) model.local_seats |= (MuYgU8)(1u << k);
    }
}

int mu_lobby_set_wanted(void)
{
    MuLobbyInfo info;
    return mu_lobby_info(&info) && info.phase == 1 && info.set_on && info.set_seat >= 0 && info.set_seat <= 1 &&
           (info.rule_special < 14 || info.rule_special >= 19);   /* Volleyball, Stadium, Smashketball and Soccer have their own stages: nothing to strike */
}

const MuMatchState* mu_lobby_set_match_state(void)
{
    return &names;
}

/* The model as the room's set stands, before its steps. */
static int build(const MuLobbyInfo* info)
{
    MuRankedSetupResult previous;
    unsigned target = info->set_target ? info->set_target : 1, k;
    static const MuYgU8 strike_seconds[3] = {30, 30, 10}, counterpick_seconds[4] = {30, 30, 45, 45};
    memset(&policy, 0, sizeof policy);
    policy.version = 1;
    policy.available = 1;
    for (k = 0; k < 5; k++) policy.starters[k] = info->set_starters[k];
    for (k = 0; k < 6; k++) policy.counterpicks[k] = info->set_stages[k];
    /* Slippi's game 1: seat 0 strikes 1, seat 1 strikes 2, seat 0 strikes 1 (lobby_state set_steps). */
    policy.strike_players[0] = 0; policy.strike_players[1] = 1; policy.strike_players[2] = 0;
    policy.strike_counts[0] = 1; policy.strike_counts[1] = 2; policy.strike_counts[2] = 1;
    policy.color_players[0] = 0; policy.color_players[1] = 1;
    policy.ban_count = info->set_bans;
    memcpy(policy.strike_seconds, strike_seconds, sizeof strike_seconds);
    memcpy(policy.counterpick_seconds, counterpick_seconds, sizeof counterpick_seconds);
    policy.color_seconds[0] = policy.color_seconds[1] = 30;
    policy.grace_seconds = 3;
    policy.wait_seconds = 15;

    memset(&set, 0, sizeof set);
    /* Its pips: a game each the set can last; First to 10 has more than the screen holds, so a score line. */
    set.max_games = 2 * target - 1 <= 9 ? (MuYgU8)(2 * target - 1) : 0;
    set.cur_game = (MuYgU8)(info->set_game ? info->set_game : 1);
    set.score[0] = info->set_wins[0];
    set.score[1] = info->set_wins[1];
    set.prev_winner = (MuYgU8)(info->set_prev == 1 ? 1 : 0);
    for (k = 0; k < info->set_played && k < 9; k++) set.game_results[k] = info->set_results[k];

    memset(&previous, 0, sizeof previous);
    for (k = 0; k < 2; k++) {
        const int port = info->set_port[k];
        if (port >= 0 && port < 6 && info->port[port].character >= 0 && info->port[port].character < 26) {
            previous.fighters[k].character = (MuYgU8)info->port[port].character;
            previous.fighters[k].color = info->port[port].costume;
        }
        memset(names.names[k], 0, sizeof names.names[k]);
        memset(names.codes[k], 0, sizeof names.codes[k]);
        if (port >= 0 && port < 6) {
            /* A team set (Team Battle; the room's players on the side's colour, the others sitting out): two or more
             * on the side show its colour's name instead of one player's tag. */
            static const char* const team_names[3] = {"RED TEAM", "BLUE TEAM", "GREEN TEAM"};
            int j, on_side = 0;
            for (j = 0; j < 6 && info->teams; j++)
                if (info->port[j].kind == 1 && info->port[j].team == info->port[port].team) on_side++;
            if (on_side > 1 && info->port[port].team < 3)
                mu_lobby_text_safe(names.names[k], team_names[info->port[port].team], sizeof names.names[k]);
            else
                mu_lobby_text_safe(names.names[k], info->port[port].name, sizeof names.names[k]);
        }
    }
    applied = 0;
    sent_step = -1;
    game = set.cur_game;
    if (!mu_ranked_setup_model_init_lobby(&model, &policy, &set, (unsigned)info->set_seat, &previous, info->set_bans,
                                          info->set_barred)) {
        OSReport("lobby set: the screen's model refused game %u\n", game);
        return 0;
    }
    local_seats(info);
    return 1;
}

/* Applies the room's steps not applied yet. A step the model refuses (or the room starting the game's steps
 * again) builds the model again from the room. */
static void follow(const MuLobbyInfo* info)
{
    if (info->set_game != game || info->set_step_count < applied) {
        build(info);
        memset(&view, 0, sizeof view);
    }
    while (applied < info->set_step_count && applied < 5) {
        const MuRankedSetupStep* s = mu_ranked_setup_current(&model);
        const unsigned player = s ? s->player : 0;
        if (!s || !mu_ranked_setup_apply(&model, player, info->set_steps[applied])) {
            OSReport("lobby set: the room's step %u (%u) didn't fit the screen; building it again\n", applied,
                     (unsigned)info->set_steps[applied][0]);
            build(info);
            memset(&view, 0, sizeof view);
            return;
        }
        if (!mu_ranked_setup_is_local(&model, player)) {
            lbAudioAx_80024030(1);   /* the opponent finished their step: the confirm sound, as Slippi's screen */
        }
        applied++;
    }
}

/* This player's step went to the room and its answer may still come. */
static int waiting(void)
{
    return sent_step == (int)model.step && model.frames < sent_at + 180;
}

static void send(const MuRankedSetupChoice* draft, int timeout)
{
    const MuRankedSetupStep* s = mu_ranked_setup_current(&model);
    MuYgU8 packet[5];
    if (!s || !mu_ranked_setup_is_local(&model, s->player) || waiting()) return;
    if (!mu_ranked_setup_packet(&model, draft, timeout, packet)) return;
    /* By the seat's own port: a guest's step goes on its behalf. */
    mu_lobby_set_step(s->player < 2 ? seat_port[s->player] : -1, packet[0], packet[3], packet[4], s->count);
    sent_step = model.step;
    sent_at = model.frames;
}

void mu_lobby_set_enter(void)
{
    MuLobbyInfo info;
    memset(&view, 0, sizeof view);
    widgets = NULL;
    active = 0;
    panic_step = 255;
    if (!mu_lobby_info(&info) || !info.set_on || !build(&info)) return;
    follow(&info);
    widgets = mu_ranked_widgets_create(&model);
    mu_ranked_view_sync(&view, &model);
    active = 1;
    lbAudioAx_80023F28(93);   /* the screen's music, as Slippi's */
    OSReport("lobby set: game %u, seat %d, %u steps\n", game, (int)info.set_seat, (unsigned)model.step_count);
}

void mu_lobby_set_frame(void)
{
    MuLobbyInfo info;
    const MuRankedSetupStep* s;
    unsigned down, repeat;
    int port;
    if (!active || !mu_lobby_info(&info)) return;
    if (info.set_on && info.set_seat >= 0) {
        follow(&info);
        local_seats(&info);
    }
    /* The player's controller is on their room port; the step's own seat's when it is played here (a guest's). */
    s = mu_ranked_setup_current(&model);
    if (s && s->player < 2 && mu_ranked_setup_is_local(&model, s->player) && seat_port[s->player] >= 0) {
        port = seat_port[s->player];
    } else {
        port = info.local_port >= 0 ? info.local_port : model.local_player < 2 && seat_port[model.local_player] >= 0
                                                            ? seat_port[model.local_player] : 0;
    }
    mu_ranked_view_sync(&view, &model);
    down = mu_ranked_pad_buttons(gm_GetButtonsTriggered((u8) port));
    repeat = mu_ranked_pad_buttons(gm_801A36C0((u8) port));
    s = mu_ranked_setup_current(&model);
    if (!waiting() && mu_ranked_view_input(&view, &model, down, repeat)) {
        send(&view.draft, 0);
        lbAudioAx_80024030(1);
    } else if ((down || repeat) && s && mu_ranked_setup_is_local(&model, s->player)) {
        lbAudioAx_80024030(2);
    }
    /* Out of time: this player's step goes with what they chose, the rest filled in pool order (as Slippi's). The
     * opponent's game does the same for theirs, so a running-out opponent is only waited for. */
    if (mu_ranked_setup_tick(&model) == MU_SETUP_LOCAL_TIMEOUT) send(&view.draft, 1);
    s = mu_ranked_setup_current(&model);
    if (s && mu_ranked_setup_is_local(&model, s->player) && panic_step != model.step &&
        model.frames >= (unsigned)(s->seconds > 3 ? s->seconds - 3 : 0) * 60) {
        lbAudioAx_80024030(4);
        panic_step = model.step;
    }
    mu_ranked_widgets_keys(widgets, port);
    mu_ranked_widgets_draw(widgets, &model, &view);
}

void mu_lobby_set_exit(void)
{
    if (widgets) mu_ranked_widgets_free(widgets);
    widgets = NULL;
    active = 0;
}
