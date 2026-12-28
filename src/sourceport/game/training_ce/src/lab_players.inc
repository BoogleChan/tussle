/* The Training Lab with up to four fighters. Included by lab.c, after its static variables.
 *
 * TM-CE's Lab is one player and one CPU, and everything it knows of the CPU (options, recordings, what it is doing) is one
 * copy. Here the player who opened the event is the Lab's player, and every other fighter is one of the Lab's CPUs, with a
 * copy of its own: the static variables and option tables hold one CPU's at a time (lab_cpu_ply), and LAB_EACH_CPU puts
 * each in turn there. Between the loops it is the one the menus show (lab_cpu_menu, "CPU to Edit"). Another player is a
 * Lab CPU whose Controlled By is their port.
 *
 * With one CPU nothing is ever swapped: the Lab is TM-CE's, with the same slots (0 and 1), which its recordings expect.
 * docs/training-ce-multiplayer-2026-12-22.md */

#define LAB_FIGHTERS 4
#define LAB_RECOVERY_MAX 16
#define LAB_OTHERS_AT 128   /* in the event's own data, after LabData: savestates keep it with the rest */

typedef struct LabOthers {
    int owner;               /* whose data LabData holds */
    LabData data[LAB_FIGHTERS];
} LabOthers;
_Static_assert(sizeof(LabData) <= LAB_OTHERS_AT, "LabData reaches the other CPUs'");
_Static_assert(LAB_OTHERS_AT + sizeof(LabOthers) <= EVENT_DATASIZE, "the other CPUs' data doesn't fit in the event's");

typedef struct LabCpu {
    EventOption cpu[OPTCPU_COUNT];
    EventOption tech[OPTTECH_COUNT];
    EventOption counter[ADV_COUNTER_COUNT][OPTCTR_COUNT];
    EventOption overlays[OVERLAY_COUNT];
    EventOption info[OPTINF_COUNT];
    EventOption chances[OPTSLOTCHANCE_COUNT];
    s16 mode, mode_prev, slot, slot_prev;    /* Recording's CPU Mode and CPU Slot: their being disabled is everyone's */
    s16 recovery[LAB_RECOVERY_MAX];          /* the character's menu is shared by two of the same */
    u8 controller;
    u8 tdi_num;
    CustomTDI tdi[TDI_HITNUM];
    int cancelled;
    int counter_slot;
    int powershield_timer;
    float locked_percent;
    int random_slot;
    RecInputData_v1 *inputs[REC_SLOTS];
    RecInputData_v1 *rerecord;
} LabCpu;

typedef struct LabEach { int next, was; } LabEach;
#define LAB_EACH_CPU for (LabEach lab_each = {0, lab_cpu_ply}; Lab_NextCpu(&lab_each);)   /* no break or return inside */

static int lab_hmn_ply = 0;
static int lab_cpu_ply = 1;
static int lab_cpu_menu = 1;
static int lab_cpus[LAB_FIGHTERS - 1] = {1};
static int lab_cpu_count = 1;
static int lab_port[LAB_FIGHTERS];           /* each fighter's controller when the event began */
static LabCpu lab_cpu_data[LAB_FIGHTERS];
static GOBJ *lab_infodisp[LAB_FIGHTERS];
static bool lab_driving;                     /* the player has a CPU this frame (Control, Record, Take Over) */
static u8 lab_driving_controller;

static GOBJ *Lab_Hmn(void) { return Fighter_GetGObj(lab_hmn_ply); }
static GOBJ *Lab_Cpu(void) { return Fighter_GetGObj(lab_cpu_ply); }
static bool Lab_Several(void) { return lab_cpu_count > 1; }

static LabOthers *Lab_Others(void) {
    return (LabOthers *)((u8 *)event_vars->event_gobj->userdata + LAB_OTHERS_AT);
}

static void Lab_SaveCpu(LabCpu *c) {
    memcpy(c->cpu, LabOptions_CPU, sizeof(c->cpu));
    memcpy(c->tech, LabOptions_Tech, sizeof(c->tech));
    memcpy(c->counter, LabOptions_AdvCounter, sizeof(c->counter));
    memcpy(c->overlays, LabOptions_OverlaysCPU, sizeof(c->overlays));
    memcpy(c->info, LabOptions_InfoDisplayCPU, sizeof(c->info));
    memcpy(c->chances, LabOptions_SlotChancesCPU, sizeof(c->chances));
    c->mode = LabOptions_Record[OPTREC_CPUMODE].val;
    c->mode_prev = LabOptions_Record[OPTREC_CPUMODE].val_prev;
    c->slot = LabOptions_Record[OPTREC_CPUSLOT].val;
    c->slot_prev = LabOptions_Record[OPTREC_CPUSLOT].val_prev;
    EventMenu *recovery = LabOptions_CPU[OPTCPU_RECOVERY].menu;
    for (int i = 0; recovery && i < recovery->option_num && i < LAB_RECOVERY_MAX; ++i)
        c->recovery[i] = recovery->options[i].val;
    c->controller = stc_cpu_controller;
    c->tdi_num = stc_tdi_val_num;
    memcpy(c->tdi, stc_tdi_vals, sizeof(c->tdi));
    c->cancelled = stc_playback_cancelled_cpu;
    c->counter_slot = stc_rndm_counter_slot;
    c->powershield_timer = stc_powershield_timer;
    c->locked_percent = cpu_locked_percent;
    c->random_slot = rec_data.cpu_rndm_slot;
    memcpy(c->inputs, rec_data.cpu_inputs, sizeof(c->inputs));
    c->rerecord = rec_data.cpu_rerecord_inputs;
}

static void Lab_LoadCpu(const LabCpu *c) {
    memcpy(LabOptions_CPU, c->cpu, sizeof(c->cpu));
    memcpy(LabOptions_Tech, c->tech, sizeof(c->tech));
    memcpy(LabOptions_AdvCounter, c->counter, sizeof(c->counter));
    memcpy(LabOptions_OverlaysCPU, c->overlays, sizeof(c->overlays));
    memcpy(LabOptions_InfoDisplayCPU, c->info, sizeof(c->info));
    memcpy(LabOptions_SlotChancesCPU, c->chances, sizeof(c->chances));
    LabOptions_Record[OPTREC_CPUMODE].val = c->mode;
    LabOptions_Record[OPTREC_CPUMODE].val_prev = c->mode_prev;
    LabOptions_Record[OPTREC_CPUSLOT].val = c->slot;
    LabOptions_Record[OPTREC_CPUSLOT].val_prev = c->slot_prev;
    EventMenu *recovery = LabOptions_CPU[OPTCPU_RECOVERY].menu;
    for (int i = 0; recovery && i < recovery->option_num && i < LAB_RECOVERY_MAX; ++i)
        recovery->options[i].val = c->recovery[i];
    stc_cpu_controller = c->controller;
    stc_tdi_val_num = c->tdi_num;
    memcpy(stc_tdi_vals, c->tdi, sizeof(c->tdi));
    stc_playback_cancelled_cpu = c->cancelled;
    stc_rndm_counter_slot = c->counter_slot;
    stc_powershield_timer = c->powershield_timer;
    cpu_locked_percent = c->locked_percent;
    rec_data.cpu_rndm_slot = c->random_slot;
    memcpy(rec_data.cpu_inputs, c->inputs, sizeof(c->inputs));
    rec_data.cpu_rerecord_inputs = c->rerecord;
}

/* This CPU's copy into the static variables. A savestate may have come back since, with another's data in LabData: its
 * owner is written beside it. */
static void Lab_UseCpu(int ply) {
    if (ply != lab_cpu_ply) {
        Lab_SaveCpu(&lab_cpu_data[lab_cpu_ply]);
        Lab_LoadCpu(&lab_cpu_data[ply]);
        lab_cpu_ply = ply;
    }
    if (Lab_Several()) {
        LabData *now = event_vars->event_gobj->userdata;
        LabOthers *others = Lab_Others();
        if (others->owner != ply) {
            others->data[others->owner] = *now;
            *now = others->data[ply];
            others->owner = ply;
        }
    }
}

static bool Lab_NextCpu(LabEach *each) {
    if (each->next < lab_cpu_count) {
        Lab_UseCpu(lab_cpus[each->next++]);
        return true;
    }
    Lab_UseCpu(each->was);
    return false;
}

static const EventOption *Lab_OverlaysOf(int ply) {
    if (ply == lab_hmn_ply) return LabOptions_OverlaysHMN;
    return ply == lab_cpu_ply ? LabOptions_OverlaysCPU : lab_cpu_data[ply].overlays;
}

static int Lab_ControlledBy(int ply) {
    const EventOption *opt = ply == lab_cpu_ply ? LabOptions_CPU : lab_cpu_data[ply].cpu;
    return opt[OPTCPU_CTRL_BY].val;
}

/* A controller nobody plays with, for a fighter that must stand still: TM-CE's is two after the player's. With all four in
 * use it is that of the CPU the player has instead of their own fighter, or else the player's own. */
static u8 Lab_NullController(void) {
    static const u8 order[3] = {2, 3, 1};
    for (int i = 0; i < 3; ++i) {
        int port = (stc_hmn_controller + order[i]) % 4;
        bool used = false;
        for (int c = 0; c < lab_cpu_count; ++c) {
            int ply = lab_cpus[c];
            int by = Lab_ControlledBy(ply);
            int own = ply == lab_cpu_ply ? stc_cpu_controller : lab_cpu_data[ply].controller;
            used |= port == own || (by != CTRLBY_NONE && port == by - CTRLBY_PORT_1);
        }
        if (!used) return port;
    }
    return lab_driving ? lab_driving_controller : stc_hmn_controller;
}

/* Who this CPU answers: whoever holds it, whoever hit it last, or else the nearest player. */
static GOBJ *Lab_Opponent(GOBJ *cpu) {
    GOBJ *hmn = Lab_Hmn();
    if (!Lab_Several()) return hmn;

    FighterData *cpu_data = cpu->userdata;
    if ((IsThrown(cpu) || CPU_IsGrabbed(cpu, hmn)) && cpu_data->grab.attacker != NULL)
        return cpu_data->grab.attacker;

    LabData *eventData = event_vars->event_gobj->userdata;
    if (cpu_data->flags.hitstun || eventData->cpu_state != CPUSTATE_START) {
        int ply = cpu_data->dmg.source_ply;
        GOBJ *source = 0 <= ply && ply < 6 && ply != cpu_data->ply ? Fighter_GetGObj(ply) : NULL;
        if (source != NULL && eventData->cpu_hitkind == HITKIND_DAMAGE)
            return source;
    }

    GOBJ *near = NULL;
    float best = 0;
    for (int ply = 0; ply < LAB_FIGHTERS; ++ply) {
        GOBJ *ft = ply == cpu_data->ply ? NULL : Fighter_GetGObj(ply);
        if (ft == NULL || Fighter_GetSlotType(ply) != 0) continue;
        FighterData *data = ft->userdata;
        if (data->flags.dead) continue;
        float dx = data->phys.pos.X - cpu_data->phys.pos.X;
        float dy = data->phys.pos.Y - cpu_data->phys.pos.Y;
        float dist = dx * dx + dy * dy;
        if (near == NULL || dist < best) {
            near = ft;
            best = dist;
        }
    }
    return near != NULL ? near : hmn;
}

static void Lab_UncancelPlayback(void) {
    stc_playback_cancelled_hmn = false;
    LAB_EACH_CPU stc_playback_cancelled_cpu = false;
}

static void Lab_ResetCpus(void) {
    LAB_EACH_CPU CPUResetVars();
}

static bool Lab_AnyCpuMode(int a, int b) {
    bool any = false;
    LAB_EACH_CPU {
        int mode = LabOptions_Record[OPTREC_CPUMODE].val;
        any |= mode == a || mode == b;
    }
    return any;
}

/* Every slot of everyone's recordings. */
#define LAB_ALL_SLOTS (REC_SLOTS * LAB_FIGHTERS)
static int Lab_AllSlots(RecInputData_v1 *out[LAB_ALL_SLOTS]) {
    int n = 0;
    for (int i = 0; i < REC_SLOTS; ++i) out[n++] = rec_data.hmn_inputs[i];
    LAB_EACH_CPU {
        for (int i = 0; i < REC_SLOTS; ++i) out[n++] = rec_data.cpu_inputs[i];
    }
    return n;
}

/* Which players may pause, change the menus and use savestates (General's "Menu and Savestates"). */

static bool Lab_PortMay(int port) {
    return LabOptions_General[OPTGEN_WHO].val == 0 || port == stc_hmn_controller;
}

void Lab_ChangeWho(GOBJ *menu_gobj, int value) {
    mu_tmce_menu_only(value ? stc_hmn_controller : -1);
}

static const char *lab_fighter_names[] = {
    "C. Falcon", "DK", "Fox", "Game & Watch", "Kirby", "Bowser", "Link", "Luigi", "Mario", "Marth", "Mewtwo", "Ness",
    "Peach", "Pikachu", "Ice Climbers", "Jigglypuff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Young Link",
    "Dr. Mario", "Roy", "Pichu", "Ganondorf",
};
static char lab_pick_text[LAB_FIGHTERS - 1][32];
static const char *lab_pick_values[LAB_FIGHTERS - 1];

void Lab_ChangeCpuPick(GOBJ *menu_gobj, int value) {
    lab_cpu_menu = lab_cpus[value];
    Lab_UseCpu(lab_cpu_menu);
    LabMenu_AdvCounter.options = LabOptions_AdvCounter[LabOptions_AdvCounter[0][OPTCTR_HITNUM].val - 1];
}

/* Who is in the match. Three or more keep the ports they chose (EventInit); one CPU is slot 1, as it always was. */
static void Lab_FindFighters(void) {
    int count = 0;
    for (int ply = 0; ply < LAB_FIGHTERS; ++ply)
        count += Fighter_GetGObj(ply) != NULL;
    lab_hmn_ply = 0;
    if (count > 2) {
        int port = *stc_css_hmnport;
        if (0 <= port && port < LAB_FIGHTERS && Fighter_GetGObj(port) != NULL)
            lab_hmn_ply = port;
    }
    lab_cpu_count = 0;
    for (int ply = 0; ply < LAB_FIGHTERS; ++ply) {
        if (Fighter_GetGObj(ply) == NULL) continue;
        lab_port[ply] = Fighter_GetControllerPort(ply);
        if (ply != lab_hmn_ply && lab_cpu_count < LAB_FIGHTERS - 1)
            lab_cpus[lab_cpu_count++] = ply;
    }
    lab_cpu_ply = lab_cpu_menu = lab_cpus[0];
}

/* The menus' rows for several fighters, taken off when there is one CPU: the Lab's menus are TM-CE's then. */
static void Lab_InitMenus(void) {
    bool others = false;
    for (int i = 0; i < lab_cpu_count; ++i)
        others |= Fighter_GetSlotType(lab_cpus[i]) == 0 && !mu_lab_part_here();
    if (!others)
        LabMenu_General.option_num = OPTGEN_WHO;
    if (mu_ev_online()) /* the memory card is each PC's own */
        LabOptions_Main[OPTLAB_EXPORT].disable = 1;
    if (!Lab_Several()) {
        LabMenu_Main.options = &LabOptions_Main[OPTLAB_CPU_PICK + 1];
        LabMenu_Main.option_num = OPTLAB_COUNT - 1;
        return;
    }
    for (int i = 0; i < lab_cpu_count; ++i) {
        int ply = lab_cpus[i];
        int kind = Fighter_GetExternalID(ply);
        sprintf(lab_pick_text[i], "%s%d %s", Fighter_GetSlotType(ply) == 0 ? "P" : "CPU ", ply + 1,
                0 <= kind && kind < (int)countof(lab_fighter_names) ? lab_fighter_names[kind] : "");
        lab_pick_values[i] = lab_pick_text[i];
    }
    LabOptions_Main[OPTLAB_CPU_PICK].values = lab_pick_values;
    LabOptions_Main[OPTLAB_CPU_PICK].value_num = lab_cpu_count;
    /* a recording file opens a match of two */
    LabOptions_Main[OPTLAB_EXPORT].disable = 1;
}

/* Is someone playing this one? Not in a part of a replay: the Lab drives both of its fighters, whoever played them. */
static bool Lab_IsPlayed(int ply) {
    return Fighter_GetSlotType(ply) == 0 && !mu_lab_part_here();
}

/* What is each CPU's own, once the first one's options are set up. */
static void Lab_InitCpu(void) {
    GOBJ *cpu = Lab_Cpu();
    FighterData *cpu_data = cpu->userdata;
    EventMenu *recovery_menu = RecoveryMenus[cpu_data->kind];
    LabOptions_CPU[OPTCPU_RECOVERY].menu = recovery_menu;
    LabOptions_CPU[OPTCPU_RECOVERY].disable = recovery_menu == 0;
    for (int i = 0; recovery_menu && i < recovery_menu->option_num; ++i)
        recovery_menu->options[i].val = 1;

    if (Lab_IsPlayed(lab_cpu_ply))
        LabOptions_CPU[OPTCPU_CTRL_BY].val = CTRLBY_PORT_1 + lab_port[lab_cpu_ply];
    cpu_data->cpu.ai = 15;
}

/* Each CPU's controller, which its recordings play through: another player's is their own; the rest take what is left. */
static void Lab_InitControllers(void) {
    u8 taken = 1 << stc_hmn_controller;
    for (int i = 0; i < lab_cpu_count; ++i) {
        if (Lab_IsPlayed(lab_cpus[i]))
            taken |= 1 << lab_port[lab_cpus[i]];
    }
    LAB_EACH_CPU {
        if (Lab_IsPlayed(lab_cpu_ply)) {
            stc_cpu_controller = lab_port[lab_cpu_ply];
        } else {
            for (int i = 1; i < 4; ++i) {
                stc_cpu_controller = (stc_hmn_controller + i) % 4;
                if (!(taken & 1 << stc_cpu_controller)) break;
            }
            taken |= 1 << stc_cpu_controller;
        }
    }
}

/* The other CPUs begin as copies of the first. */
static void Lab_InitOthers(void) {
    Lab_InitCpu();
    if (Lab_Several()) {
        LabOthers *others = Lab_Others();
        int first = lab_cpu_ply;
        s16 controlled = LabOptions_CPU[OPTCPU_CTRL_BY].val;
        LabOptions_CPU[OPTCPU_CTRL_BY].val = CTRLBY_NONE;
        others->owner = first;
        for (int i = 1; i < lab_cpu_count; ++i) {
            LabCpu *c = &lab_cpu_data[lab_cpus[i]];
            Lab_SaveCpu(c);
            for (int slot = 0; slot < REC_SLOTS; ++slot)
                InitInputSlot(&c->inputs[slot]);
            InitInputSlot(&c->rerecord);
            others->data[lab_cpus[i]] = *(LabData *)event_vars->event_gobj->userdata;
        }
        LabOptions_CPU[OPTCPU_CTRL_BY].val = controlled;
        for (int i = 1; i < lab_cpu_count; ++i) {
            Lab_UseCpu(lab_cpus[i]);
            Lab_InitCpu();
        }
        Lab_UseCpu(first);
    }
    Lab_InitControllers();
}
