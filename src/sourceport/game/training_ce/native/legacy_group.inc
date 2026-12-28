/* Training Mode CE, native build: several players in Attack on Shield and Combo Training
 * (docs/training-ce-multiplayer-2026-12-22.md). Included by legacy_common.c.
 *
 * The events were made for player 0 and a CPU in slot 1. With more than one player they keep their doors' slots, the CPU
 * has a free one (or is a fifth fighter), and a window after the event's own hands its part to a player: the CPU is put
 * to sleep and the event leaves that player's controls alone. With one player nothing here changes anything. */

LgGroup lg_group = { 0 };
extern int mu_tmce_legacy_away;

#define GROUP_WINDOWS 3
static u8 group_info[16];
static char group_text[1024];
static int group_first;      /* the first of these windows: after the event's own */
static int group_people[4];  /* the players' slots */

static int group_find(void)
{
    int i;
    lg_group.count = 0;
    lg_group.cpu = 1;
    for (i = 0; i < 6; i++) {
        if (Fighter_GetGObj(i) == 0)
            continue;
        if (Fighter_GetSlotType(i) == PKIND_CPU)
            lg_group.cpu = i;
        else if (lg_group.count < 4)
            group_people[lg_group.count++] = i;
    }
    lg_group.target = lg_group.cpu;
    mu_tmce_legacy_away = -1;
    return lg_group.count > 1;
}

static char *group_add(char *to, const char *text)
{
    int n = strlen((char *) text) + 1;
    memcpy(to, text, n);
    return to + n;
}

/* The event's windows with three more: Target, Players Can Hit, Menu. */
void lg_GroupInit(LgMenuData *md)
{
    static const char *const player_text[4] = { "Player 1", "Player 2", "Player 3", "Player 4" };
    const char *from = md->window_text;
    const char *end = from;
    char *to = group_text;
    int w, n, i;

    if (!group_find())
        return;
    group_first = md->window_info[0] + 1;
    group_info[0] = md->window_info[0] + GROUP_WINDOWS;
    for (w = 0; w < group_first; w++) {
        group_info[1 + w] = md->window_info[1 + w];
        for (n = 0; n < md->window_info[1 + w] + 2; n++)   /* the title and the options */
            end = end[0] == 0 ? lg_RAndDPadChangesEventOption_GetNextString(end) : end + strlen((char *) end) + 1;
    }
    memcpy(to, from, end - from);
    to += end - from;
    group_info[1 + group_first] = lg_group.count;
    to = group_add(to, "Target");
    to = group_add(to, "CPU");
    for (i = 0; i < lg_group.count; i++)
        to = group_add(to, player_text[group_people[i] & 3]);
    group_info[2 + group_first] = 1;
    to = group_add(to, "Players Can Hit");
    to = group_add(to, "Off");
    to = group_add(to, "On");
    group_info[3 + group_first] = 1;
    to = group_add(to, "Menu");
    to = group_add(to, "Everyone");
    group_add(to, "First Player");
    md->window_info = group_info;
    md->window_text = group_text;
    mu_tmce_ev_apart_set(1);
}

static GOBJ *group_gobj(int n) { return Fighter_GetGObj(group_people[n]); }

/* The CPU away while a player has its part. */
static void group_cpu_away(void)
{
    GOBJ *cpu = Fighter_GetGObj(lg_group.cpu);
    int away = lg_group.target != lg_group.cpu;
    mu_tmce_legacy_away = away ? lg_group.cpu : -1;
    if (away) {
        GOBJ *follower = lg_CheckIfPlayerHasAFollower(cpu, 0);
        Fighter_EnterSleep(cpu, 0);
        if (follower != 0)
            Fighter_EnterSleep(follower, 0);
    }
    mu_tmce_ev_hud_hide(lg_group.cpu, away);
}

LgSaveSlot *lg_GroupSlot(LgSaveState *ss, int slot)
{
    int i;
    for (i = 0; i < 6; i++) {
        if (lg_SaveState_GetPlayerDataPointer(i, 0, 0, 0) == slot)
            return &ss->player[i];
    }
    return &ss->player[0];
}

void lg_GroupLoad(LgSaveState *ss)
{
    lg_SaveState_Load(ss);
    if (lg_group.count > 1)
        group_cpu_away();
}

/* Who the target has to do with: the one who holds or throws it, then the one whose hit it is still in, then the nearest. */
static FighterData *group_attacker(FighterData *target, GOBJ **gobj)
{
    int state = target->state_id;
    GOBJ *found = 0;
    float best = 0.0F;
    int n;

    if ((state >= 0xDF && state <= 0xE8) || (state >= 0xEF && state <= 0x12F))
        found = lg_FtPtr(target, 0x1A58);
    if (found == 0 && (LGC_HURT(state) || state == 0x26)) {
        int ply = lg_FtU32(target, 0x18C4);
        for (n = 0; n < lg_group.count; n++) {
            if (group_people[n] == ply && ply != lg_group.target)
                found = group_gobj(n);
        }
    }
    for (n = 0; found == 0 && n < lg_group.count; n++) {
        GOBJ *g = group_gobj(n);
        FighterData *fp = g->userdata;
        float d = __builtin_fabsf(fp->phys.pos.X - target->phys.pos.X) + __builtin_fabsf(fp->phys.pos.Y - target->phys.pos.Y);
        if (group_people[n] != lg_group.target && (*gobj == 0 || d < best)) {
            *gobj = g;
            best = d;
        }
    }
    if (found != 0)
        *gobj = found;
    return (*gobj)->userdata;
}

/* The event's two: p2 the target, p1 the player it answers. 1 when the target's part changed hands: start over. */
int lg_GroupPoint(LgPlayers *pl, LgEventData *ed)
{
    LgMenuData *md = ed->menu;
    int changed = 0;

    if (lg_group.count < 2)
        return 0;
    if (LG_TOGGLED(md, group_first) != 0) {
        int pick = LG_OPTION(md, group_first);
        int target = pick == 0 ? lg_group.cpu : group_people[pick - 1];
        if (target != lg_group.target) {
            lg_SaveState_Load(&ed->savestate);   /* the CPU may be asleep */
            mu_tmce_legacy_away = -1;
            lg_group.target = target;
            changed = 1;
        }
    }
    if (LG_TOGGLED(md, group_first + 1) != 0)
        mu_tmce_ev_apart_set(!LG_OPTION(md, group_first + 1));
    if (LG_TOGGLED(md, group_first + 2) != 0)
        mu_tmce_menu_only(LG_OPTION(md, group_first + 2) ? *stc_css_hmnport : -1);
    mu_tmce_ev_target(lg_group.target);
    pl->p2_gobj = Fighter_GetGObj(lg_group.target);
    pl->p2 = pl->p2_gobj->userdata;
    pl->p1_gobj = 0;
    pl->p1 = group_attacker(pl->p2, &pl->p1_gobj);
    return changed;
}

int lg_GroupHumanTarget(void) { return lg_group.count > 1 && lg_group.target != lg_group.cpu; }

/* After the event has put its fighters in their places and before it saves them. */
void lg_GroupPlaced(void) { if (lg_group.count > 1) group_cpu_away(); }

/* A line of players: the n-th who isn't the target, or 0. */
GOBJ *lg_GroupPlayer(int n)
{
    int i;
    for (i = 0; i < lg_group.count; i++) {
        if (group_people[i] != lg_group.target && n-- == 0)
            return group_gobj(i);
    }
    return 0;
}

/* A fighter and its follower in Wait on the ground there. 0 when there is no ground. */
int lg_GroupPlace(GOBJ *gobj, float x, float y, float facing)
{
    GOBJ *follower = lg_CheckIfPlayerHasAFollower(gobj, 0);
    float gx, gy;
    int line;
    int k;

    /* (from just above: not a platform over it) */
    if (!raycast_ground(x, y + 2.0F, x, y - 10.0F, &gx, &gy, &line))
        return 0;
    for (k = 0; k < 2; k++) {
        GOBJ *g = k == 0 ? gobj : follower;
        FighterData *fp;
        if (g == 0)
            continue;
        fp = g->userdata;
        Fighter_InitData(g);
        fp->facing_direction = facing;
        fp->phys.pos.X = gx;
        fp->phys.pos.Y = gy;
        lg_FtSetU32(fp, 0x83C, line);
        Fighter_EnterWait(g);
        lg_UpdatePosition(g);
        EnvironmentCollision_WaitLanding(g);
        Fighter_SetGrounded(fp);
        lg_UpdateCameraBox(g);
    }
    return 1;
}

/* A saved fighter (and its follower's backup) at this X. */
static void group_saved_at(LgSaveSlot *slot, float x, float facing)
{
    if (slot->main != 0) {
        slot->main->phys.pos.X = x;
        slot->main->facing_direction = facing;
    }
    if (slot->follower != 0) {
        slot->follower->phys.pos.X = x;
        slot->follower->facing_direction = facing;
    }
}

/* Attack on Shield's next try: the target on one side, the players on the other from `start` out, up to `furthest`. */
void lg_GroupRandomSides(LgSaveState *ss, float target_x, int start, int furthest)
{
    float side = HSD_Randi(2) == 0 ? -1.0F : 1.0F;
    int count = 0, turn, base, n;
    const float step = 8.0F;

    while (lg_GroupPlayer(count) != 0)
        count++;
    if (count == 0)
        return;
    base = start + HSD_Randi(furthest - start - (count - 1) * (int) step);
    turn = HSD_Randi(count);
    for (n = 0; n < count; n++) {
        FighterData *fp = lg_GroupPlayer(n)->userdata;
        group_saved_at(lg_GroupSlot(ss, fp->ply), side * ((float) base + step * (float) ((n + turn) % count)), -side);
    }
    group_saved_at(lg_GroupSlot(ss, lg_group.target), -side * target_x, side);
}

/* A player's own DPad: moves the target in front of them, sets its percent. */
void lg_GroupDPad(LgSaveState *ss, int may_move)
{
    LgSaveSlot *slot = lg_GroupSlot(ss, lg_group.target);
    int n;
    for (n = 0; n < lg_group.count; n++) {
        GOBJ *g = group_gobj(n);
        FighterData *fp = g->userdata;
        if (!mu_tmce_menu_may(fp->pad_index))
            continue;
        if (may_move && group_people[n] != lg_group.target)
            lg_MoveCPU(g, Fighter_GetGObj(lg_group.target), ss);
        dpad_percent(slot, group_people[n], lg_group.target);
    }
}

/* Did anyone with the savestates press DPad right (to save)? */
int lg_GroupSavePressed(void)
{
    int n;
    for (n = 0; n < lg_group.count; n++) {
        FighterData *fp = group_gobj(n)->userdata;
        if (mu_tmce_menu_may(fp->pad_index) && (lg_FtU32(fp, 0x668) & PAD_BUTTON_DPAD_RIGHT))
            return 1;
    }
    return 0;
}
