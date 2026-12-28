/* Several players in one event (docs/training-ce-multiplayer-2026-12-22.md): who is there, and the two menu rows they
 * get. Included by lcancel.c, ledgedash.c and wavedash.c, whose menus begin with MU_PLAYERS_ROWS. */
#ifndef MU_PLAYERS_INC
#define MU_PLAYERS_INC

#define PLAYERS_MAX 4
static int players;                  // how many
static int player_slot[PLAYERS_MAX]; // their slots, in port order: several keep their ports, so there may be gaps

static const char *Players_WhoText[] = {"Everyone", "First Player"};

enum { OPT_PLAYERS_HIT, OPT_PLAYERS_WHO, PLAYERS_ROWS };

static void Players_ChangeHit(GOBJ *menu_gobj, int value) {
    mu_tmce_ev_apart_set(!value);
}
static void Players_ChangeWho(GOBJ *menu_gobj, int value) {
    mu_tmce_menu_only(value ? *stc_css_hmnport : -1);
}

#define MU_PLAYERS_ROWS \
    { \
        .kind = OPTKIND_TOGGLE, \
        .name = "Players Can Hit", \
        .desc = {"Off: players pass through each other and", \
                 "can hang from the same ledge."}, \
        .OnChange = Players_ChangeHit, \
    }, \
    { \
        .kind = OPTKIND_STRING, \
        .value_num = countof(Players_WhoText), \
        .name = "Menu", \
        .desc = {"Choose who can open this menu."}, \
        .values = Players_WhoText, \
        .OnChange = Players_ChangeWho, \
    }

/* At the event's start. One player has the menu as Training Mode CE made it, without the rows. */
static void Players_Init(EventMenu *menu, EventOption *options, int option_num) {
    players = 0;
    for (int i = 0; i < PLAYERS_MAX; ++i) {
        if (Fighter_GetGObj(i) != 0)
            player_slot[players++] = i;
    }
    int skip = players > 1 ? 0 : PLAYERS_ROWS;
    menu->options = options + skip;
    menu->option_num = option_num - skip;
    menu->cursor = menu->scroll = 0;
    options[OPT_PLAYERS_HIT].val = 0;
    options[OPT_PLAYERS_WHO].val = 0;
    mu_tmce_ev_apart_set(players > 1);
}

/* The colour of the n-th player's things on screen; one player's stay as they are. */
static GXColor Players_Color(int n, GXColor alone) {
    if (players < 2) return alone;
    GXColor color = Fighter_GetPlyHUDColor(player_slot[n]);
    color.a = alone.a;
    return color;
}

#endif
