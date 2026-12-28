/* Training Mode CE, native build: event mode and its CSS, game side.
 *
 * The console patches (ASM/training-mode/Custom Events and Hooks/OnCSSLoad.asm) as hand-written C
 * in the decomp's types. Each function here is called from the decomp statement its patch address
 * lands on, and only while mu_tmce_active() (see mu_tmce_event.h for the call sites). The event
 * data itself (names, CSS type, allowed characters...) comes from TM-CE's own C, the eventMenu
 * module (tmce/src/events.c, exports prefixed tmce_eventMenu_).
 *
 * TM-CE: Training Mode - Community Edition, by UnclePunch and the TM-CE contributors. */
#include <dolphin/os.h>
#include "mu_lab_part.h"
extern int mu_tmce_onload_fileno;   /* mu_tmce.c */
extern signed char mu_tmce_onload_slot;
#include <melee/ft/forward.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A36.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gm_1B03.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmmenumode.h>
#include <melee/gm/gmscdata.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/gm/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbdvd.h>
#include <melee/lb/types.h>
#include <melee/ft/inlines.h>
#include <melee/ft/types.h>
#include <melee/if/ifstatus.h>
#include <melee/if/types.h>
#include <melee/mn/types.h>
#include <melee/pl/player.h>
#include <melee/pl/types.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/gobjuserdata.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/sislib.h>

#include "mu_native.h"
#include "mu_lab_buttons.h"
#include "mu_tmce_event.h"
#include "mu_event_online.h"

/* ---- TM-CE's side ---- */
int mu_tmce_event_page(void); /* tmce/native/tmce_runtime.c */
HSD_Archive* MEX_LoadRelArchive(char* file, void* functions, char* symbol);
void mu_tmce_legacy_enter_vs(StartMeleeData* md, int page, int event_id, struct gm_804D6900_t** level_slot);

/* events.c AllowedCharacters: CSSID bit masks, -1 = everyone */
typedef struct TmceAllowedCharacters {
    int hmn;
    int cpu;
} TmceAllowedCharacters;

char* tmce_eventMenu_GetEventName(int page, int event);
char* tmce_eventMenu_GetEventFile(int page, int event);
char* tmce_eventMenu_GetCSSFile(int page, int event);
unsigned char tmce_eventMenu_GetCSSType(int page, int event);
unsigned char tmce_eventMenu_GetIsSelectStage(int page, int event);
signed char tmce_eventMenu_GetCPUFighter(int page, int event);
short tmce_eventMenu_GetStage(int page, int event);
TmceAllowedCharacters* tmce_eventMenu_GetEventCharList(int event, int page);
void tmce_eventMenu_EventInit(int page, int event, void* match_init);

static int group_pair;   /* the match is a player and a CPU whatever the doors say: a recording's, or practice's */

/* the event being played (MemcardData + 0x535) */
static inline struct EventData* ev_data(void)
{
    return &gmMainLib_804D3EE0->vs.unk_530;
}

static inline int ev_id(void)
{
    return ev_data()->unk_535;
}

/* TM-CE keeps its event CSS choices where the training mode keeps its own (MemcardData + 0xD10) */
static inline VsModeData* ev_backup(void)
{
    return &gmMainLib_804D3EE0->modes.table[GmVsMode_Training];
}

/* ============================================================================================
 * CSS and SSS / Load CSS + Preload CPU.asm (onEnterCss+0x20)
 * The CSS's KO counter, the event's CSS type in place of 0xE, and the event's fixed CPU and stage
 * written to the preload table.
 * ============================================================================================ */
unsigned char mu_tmce_ev_css_enter(CSSData* css)
{
    int page = mu_tmce_event_page();
    int event = ev_id();
    struct GameCache* cache = &lbDvd_GetPreloadCacheScene()->game_cache;
    unsigned char css_type;
    int cpu;
    int stage;

    group_pair = 0;
    css->ko_counts = gmVsMelee_GetKOCounts();
    css_type = tmce_eventMenu_GetCSSType(page, event);
    cpu = (signed char) tmce_eventMenu_GetCPUFighter(page, event);
    stage = (signed char) tmce_eventMenu_GetStage(page, event); /* extsb on the console */

    if (cpu != -1) {
        cache->entries[1].char_id = cpu;
    }
    if (stage != -1) {
        cache->stkind = stage;
    }
    return css_type;
}

/* ============================================================================================
 * CSS and SSS / Backup HMN And CPU Choices / Restore Event CPU.asm (onEnterCss+0x38)
 * In place of gm_801B06B0: the human's last choice from TM-CE's backup, then the CPU's: the backup
 * when the event allows every CPU, otherwise the first allowed one in its first costume.
 * ============================================================================================ */

/* CSSID (icon order) to external character ID */
static const u8 cssid_to_ckind[25] = {
    CKind_DrMario, CKind_Mario,   CKind_Luigi,   CKind_Koopa,     CKind_Peach,  CKind_Yoshi,
    CKind_Donkey,  CKind_Captain, CKind_Ganon,   CKind_Falco,     CKind_Fox,    CKind_Ness,
    CKind_PopoNana, CKind_Kirby,  CKind_Samus,   CKind_Zelda,     CKind_Link,   CKind_CLink,
    CKind_Pichu,   CKind_Pikachu, CKind_Purin,   CKind_Mewtwo,    CKind_GameWatch, CKind_Mars,
    CKind_Emblem,
};

/* ---- Several players: VS mode's four doors ---- */

extern void* mu_tmce_ref_stc_css_hmnport;   /* mn/mncharsel.c: the port that opened the event */

/* The doors as each event's last select left them (this session's; the opener's own fighter is TM-CE's backup's) */
#define GROUP_EVENTS 32
static PlayerInitData group_last[3][GROUP_EVENTS][4];
static unsigned char group_have[3][GROUP_EVENTS];

static int group_at(int* page)
{
    int event = ev_id();
    *page = mu_tmce_event_page();
    return *page >= 0 && *page < 3 && event >= 0 && event < GROUP_EVENTS ? event : -1;
}

static int is_lab(void)
{
    return mu_tmce_event_page() == 1 && ev_id() == 0;
}

/* Techchase (page 1, event 4), Combo Training (5) and Attack on Shield (6): the players share one CPU, the fighter they
 * practise on. */
static int has_target(void)
{
    return mu_tmce_event_page() == 1 && ev_id() >= 4 && ev_id() <= 6;
}

static int is_techchase(void)
{
    return mu_tmce_event_page() == 1 && ev_id() == 4;
}

int mu_tmce_ev_has_cpu(void)
{
    return is_lab() || has_target();
}

int mu_tmce_ev_code(void)
{
    int page;
    const int event = mu_tmce_ev_css_group() ? group_at(&page) : -1;
    return event < 0 ? -1 : page * 100 + event;
}

int mu_tmce_ev_css_group(void)
{
    return mu_tmce_active() && gm_GetCurrentGameMode() == GM_EVENT &&
           tmce_eventMenu_GetCSSType(mu_tmce_event_page(), ev_id()) == VS_MELEE;
}

/* The events with several players take four, Techchase two. The Lab and Eggs-ercise take CPUs too; L-Cancel, Ledgedash and
 * Wavedash (page 1, events 1 to 3) are for players only; the events with a target take one, which is the target. */
int mu_tmce_ev_css_ports(int* cpus)
{
    extern const char* mu_test_getenv(const char* name);
    const char* v = mu_test_getenv("MELEE_TEST_CSS_PORTS");   /* tests only: "2" two players, "4" four, neither with CPUs */
    *cpus = v != NULL || (mu_tmce_event_page() == 1 && ev_id() >= 1 && ev_id() <= 3) ? 0 : has_target() ? 1 : 4;
    return (v != NULL && *v == '2') || is_techchase() ? 2 : 4;
}

/* The fewest fighters it starts with: the Lab needs someone to practise on. */
int mu_tmce_ev_css_least(void)
{
    return is_lab() ? 2 : 1;
}

/* How much narrower than vanilla's 14.2 its doors are: the Lab has Import and Hazards between the second and the third. */
float mu_tmce_ev_css_cut(void)
{
    return is_lab() ? 2.8f : 0.0f;
}

/* Is a hand at this place on the Lab's Import or Hazards button? */
int mu_tmce_ev_css_on_button(float x, float y)
{
    return mu_tmce_ev_css_group() && is_lab() && mu_lab_on_button(x, y);
}

void mu_tmce_ev_group_alone(void)
{
    memset(group_have, 0, sizeof group_have);
}

void mu_tmce_ev_group_pair(void)
{
    group_pair = 1;
}

int mu_tmce_ev_group_is_pair(void)
{
    return group_pair;
}

/* Which port alone uses the event's menu and savestates; -1 every port (each event starts so). */
static int menu_only = -1;

void mu_tmce_menu_only(int port)
{
    menu_only = port;
}

int mu_tmce_menu_may(int port)
{
    return (menu_only < 0 || port == menu_only) && !mu_contest_on();
}

static int apart;

void mu_tmce_ev_apart_set(int on)
{
    apart = on;
}

int mu_tmce_ev_apart(void)
{
    return apart && mu_tmce_active() && gm_GetCurrentGameMode() == GM_EVENT;
}

/* The fighter the others practise on: a team of its own, so that they can hit it while they are apart. (Every frame: a
 * savestate brings its own back.) */
void mu_tmce_ev_target(int slot)
{
    int i, k;
    for (i = 0; i < 6; i++) {
        const int team = i == slot;
        if (Player_GetPlayerSlotType(i) == Gm_PKind_NA) {
            continue;
        }
        Player_SetTeam(i, team);
        for (k = 0; k < 2; k++) {
            HSD_GObj* gobj = Player_GetEntityAtIndex(i, k);
            if (gobj != NULL) {
                GET_FIGHTER(gobj)->team = (u8) team;
            }
        }
    }
}

/* How many hits everyone's combo on this fighter has. */
int mu_tmce_ev_combo_on(int slot)
{
    const struct pl_x5EC_t* hits = Player_GetUnk6A8Ptr(slot);
    int n = 0;
    int i;
    for (i = 0; i < 6; i++) {
        n += hits->x10[i].x4;
    }
    return n;
}

/* The percent on the HUD: gone while its fighter is away. */
void mu_tmce_ev_hud_hide(int slot, int hide)
{
    ifStatus_HudInfo.players[slot].flags.hide_all_digits = hide != 0;
}

/* The CPU the players practise on: the one in a door, or the last one there was (four players can have every door). */
static const PlayerInitData* target_cpu(const CSSData* css, PlayerInitData* last)
{
    int i;
    for (i = 0; i < 4; i++) {
        const PlayerInitData* p = &css->vs.start.players[i];
        if (p->slot_type == Gm_PKind_Cpu && p->ckind < ChKind_None) {
            return p;
        }
    }
    *last = ev_backup()->start.players[1];
    if (last->ckind == CKind_Seak) {
        last->ckind = CKind_Zelda;
    }
    if (last->ckind < 0 || last->ckind >= CKind_Playable_Count || (!mu_ev_online() && !gm_IsCKindUnlocked(last->ckind))) {
        last->ckind = CKind_Fox;   /* none yet: training mode's own first CPU */
        last->color = 0;
    }
    return last;
}

/* Every door but the opener's is closed until someone opens it, as VS mode's own are. */
static void group_restore(CSSData* css, unsigned char port)
{
    PlayerInitData* p = css->vs.start.players;
    int page;
    const int event = group_at(&page);
    int others = 0;
    int i;

    if (port >= 4) {
        port = 0;
    }
    if (event >= 0 && group_have[page][event]) {
        for (i = 0; i < 4; i++) {
            if (i != port) {
                p[i] = group_last[page][event][i];
                others += p[i].slot_type == Gm_PKind_Human || p[i].slot_type == Gm_PKind_Cpu;
            }
        }
    }
    p[port].slot_type = Gm_PKind_Human;
    if (mu_tmce_ev_has_cpu() && others == 0) {   /* these open with their CPU there, the last one practised on */
        PlayerInitData last;
        const PlayerInitData* from = target_cpu(css, &last);
        PlayerInitData* cpu = &p[port == 0 ? 1 : 0];
        if (from == &last) {
            cpu->slot_type = Gm_PKind_Cpu;
            cpu->ckind = last.ckind;
            cpu->color = last.color;
            cpu->nametag = 0x78;
        }
    }
}

/* The doors' players and the CPU they practise on, which comes last: one player is slot 0 and the CPU slot 1, as always;
 * Techchase's two are slots 0 (who opened it) and 1 with the CPU in 2; three or more fighters keep their doors, and with
 * four players the CPU is a fifth fighter. */
static int target_players(PlayerInitData* out, int n)
{
    const CSSData* css = gm_Mode_Event_States[0].info.enter_data;
    const int opener = *(s8*) mu_tmce_ref_stc_css_hmnport;
    PlayerInitData last, cpu, one, two, none = out[5];   /* (the last two slots are never a door's) */
    const PlayerInitData* from = target_cpu(css, &last);
    int people = 0;
    int cpu_door = -1;
    int i;

    for (i = 0; i < 4; i++) {
        if (out[i].slot_type == Gm_PKind_Cpu) {
            cpu_door = i;
            out[i] = none;
        } else if (out[i].slot_type == Gm_PKind_Human) {
            people++;
        }
    }
    (void) n;
    cpu = none;
    cpu.slot_type = Gm_PKind_Cpu;
    cpu.ckind = from->ckind == CKind_Zelda ? CKind_Seak : from->ckind;   /* as EventInit makes the CPU */
    cpu.color = from->color;
    cpu.cpu_level = from->cpu_level;
    if (people <= 1 || is_techchase()) {
        one = two = none;
        for (i = 0; i < 4; i++) {
            if (out[i].slot_type != Gm_PKind_Human) {
                continue;
            }
            if (one.slot_type != Gm_PKind_Human || i == opener) {
                two = one;
                one = out[i];
            } else {
                two = out[i];
            }
            out[i] = none;
        }
        out[0] = one;
        out[1] = two;
        cpu_door = people > 1 ? 2 : 1;
    } else {
        for (i = 0; cpu_door < 0 && i < 5; i++) {
            if (out[i].slot_type != Gm_PKind_Human) {
                cpu_door = i;
            }
        }
    }
    cpu.slot = cpu_door + 1;
    out[cpu_door] = cpu;
    return people + 1;
}

/* Whoever pauses one: any player who has the menu (vanilla's event mode asks player 0 alone). The match is there 2 frames
 * after the select (a disc took seconds), so the START that began it has to be let go first. */
static int legacy_held;   /* bit = port */
static int legacy_new;    /* frames in which the controllers settle: a held button reads as pressed anew */
static int legacy_pauser(void)
{
    int port, slot;
    if (legacy_new > 0) {
        legacy_new--;
        return -1;
    }
    for (port = 0; port < 4; port++) {
        if (!(HSD_PadCopyStatus[port].button & HSD_PAD_START)) {
            legacy_held &= ~(1 << port);
        }
    }
    for (port = 0; port < 4; port++) {
        const HSD_PadStatus* pad = &HSD_PadCopyStatus[port];
        if (pad->err != 0 || !(pad->trigger & HSD_PAD_START) || !mu_tmce_menu_may(port) || (legacy_held & (1 << port))) {
            continue;
        }
        for (slot = 0; slot < 4; slot++) {
            if (Player_GetPlayerSlotType(slot) == Gm_PKind_Human && Player_GetPadPort(slot) == port) {
                return port;
            }
        }
    }
    return -1;
}

/* onEnterVs, an original event for several: it made player 0 and the CPU in slot 1, and the others are made like them. */
void mu_tmce_ev_legacy_players(StartMeleeData* md)
{
    PlayerInitData doors[6], player, cpu;
    int i, n;

    if (!mu_tmce_ev_css_group() || group_pair || !has_target() ||
        tmce_eventMenu_GetEventFile(mu_tmce_event_page(), ev_id()) != NULL) {
        return;
    }
    player = md->players[0];
    cpu = md->players[1];
    for (i = 0; i < 6; i++) {
        doors[i] = md->players[5];
        doors[i].slot_type = Gm_PKind_NA;
    }
    n = mu_tmce_ev_group_players(doors);
    for (i = 0; i < 6; i++) {
        PlayerInitData* p = &md->players[i];
        if (doors[i].slot_type == Gm_PKind_Human) {
            *p = player;
            p->nametag = doors[i].nametag;
            p->rumble_enabled = gm_RumbleEnabledForPlayer(doors[i].slot - 1, p->nametag);
        } else if (doors[i].slot_type == Gm_PKind_Cpu) {
            *p = cpu;
        } else {
            *p = doors[i];
            continue;
        }
        p->ckind = doors[i].ckind;
        p->color = doors[i].color;
        p->slot = doors[i].slot;
    }
    for (i = 0; i < 6; i++) {
        if (doors[i].slot_type != Gm_PKind_NA) {
            n = i + 1;
        }
    }
    md->rules.x0_3 = n;   /* the HUD's places: up to the last slot in use, as an empty port has its place in VS mode */
}

/* Several players keep their doors' slots, so that everyone has the port and the colour they chose. One player alone is
 * slot 0 with their port's controller, as the other events' one player is; so is the Lab's with one other fighter, who is
 * slot 1 then, as its CPU always was (its recordings are made for those two slots). */
int mu_tmce_ev_group_players(void* match_players)
{
    PlayerInitData* out = match_players;
    const PlayerInitData* door = ((CSSData*) gm_Mode_Event_States[0].info.enter_data)->vs.start.players;
    int n = 0;
    int last = 0;
    int i;

    for (i = 0; i < 4; i++) {
        if ((door[i].slot_type != Gm_PKind_Human && door[i].slot_type != Gm_PKind_Cpu) || door[i].ckind >= ChKind_None) {
            continue;
        }
        out[i].ckind = door[i].ckind;
        out[i].color = door[i].color;
        out[i].slot_type = door[i].slot_type;
        out[i].slot = i + 1;   /* the port of its controller */
        if (door[i].slot_type == Gm_PKind_Human) {
            out[i].nametag = door[i].nametag;
        } else {
            out[i].cpu_level = door[i].cpu_level;
        }
        last = i;
        n++;
    }
    if (n == 1 && last != 0) {
        PlayerInitData none = out[0];
        out[0] = out[last];
        out[last] = none;
    }
    if (has_target()) {
        return target_players(out, n);
    }
    if (is_lab()) {
        const int opener = *(s8*) mu_tmce_ref_stc_css_hmnport;
        for (i = 0; i < 4; i++) {
            if (out[i].slot_type == Gm_PKind_Cpu && out[i].ckind == CKind_Zelda) {
                out[i].ckind = CKind_Seak;   /* as EventInit makes the CPU */
            }
        }
        if (n == 2 && opener >= 0 && opener < 4 && out[opener].slot != 0) {
            PlayerInitData none, one = out[opener], two;
            int other = -1, spare = -1;
            for (i = 0; i < 4; i++) {
                if (i != opener && (out[i].slot_type == Gm_PKind_Human || out[i].slot_type == Gm_PKind_Cpu)) {
                    other = i;
                } else if (i != opener) {
                    spare = i;
                }
            }
            if (other >= 0 && spare >= 0) {
                two = out[other];
                none = out[spare];
                out[opener] = none;
                out[other] = none;
                out[0] = one;
                out[1] = two;
            }
        }
    }
    return n;
}

/* The players of an online event (mu_event_online.c), who chose their fighters on another select. */
void mu_tmce_ev_online_doors(CSSData* css, const MuEventOnline* ev)
{
    struct EventData* data = ev_data();
    int i;
    mu_tmce_ev_css_enter(css);
    gm_801B06B0(css, VS_MELEE, ev->door[ev->opener].character, 0, ev->door[ev->opener].costume, 0x78, 0, ev->opener);
    for (i = 0; i < 4; i++) {
        PlayerInitData* p = &css->vs.start.players[i];
        const MuEventDoor* d = &ev->door[i];
        if (d->kind < 0) {
            p->slot_type = Gm_PKind_NA;
            p->ckind = ChKind_None;
            continue;
        }
        p->slot_type = d->kind == 1 ? Gm_PKind_Cpu : Gm_PKind_Human;
        p->ckind = d->character;
        p->color = d->costume;
        p->cpu_level = d->cpu_level;
        p->nametag = 0x78;
    }
    css->pending_scene_change = 0;
    mu_tmce_ev_css_load_ssm(css);
    data->x2 = ev->door[ev->opener].character;   /* (an original event's player 0, before the doors' take their slots) */
    data->x3 = ev->door[ev->opener].costume;
    data->nametag = 0x78;
    data->x8 = data->x9 = data->xA = -1;
}

static int ev_chosen = -1;   /* by the event menu, for the select it opens */
MU_EXCLUSIONS(ev_chosen, MU_EXCLUDE(ev_chosen))

void mu_tmce_ev_css_choose(int ckind)
{
    PlayerInitData* p = &ev_backup()->start.players[0];
    if (p->ckind != ckind) {
        p->ckind = (s8) ckind;
        p->color = 0;
    }
    ev_chosen = ckind;
}

void mu_tmce_ev_css_restore(CSSData* css, unsigned char css_type, unsigned char port)
{
    VsModeData* bak = ev_backup();
    TmceAllowedCharacters* allowed;
    s8 ckind;
    s8 color;
    int i;

    /* RESTORE HMN */
    gm_801B06B0(css, css_type, bak->start.players[0].ckind, 0, bak->start.players[0].color,
                bak->start.players[0].nametag, 0, port);

    if (css_type == VS_MELEE) {
        group_restore(css, port);
        return;
    }

    /* RESTORE CPU */
    allowed = tmce_eventMenu_GetEventCharList(ev_id(), mu_tmce_event_page());
    if (allowed->cpu == -1) {
        color = bak->start.players[1].color;
        ckind = bak->start.players[1].ckind;
        if (ckind == CKind_Seak) {
            ckind = CKind_Zelda;
        }
    } else {
        /* the ASM loops until it finds a set bit; a mask with none of the 25 set would run away */
        for (i = 0; i < 25 && !(allowed->cpu & (1 << i)); i++) {
        }
        ckind = cssid_to_ckind[i < 25 ? i : 0];
        color = 0;
    }
    gm_801B07B4(css, ckind, 1, color, bak->start.players[1].nametag, 0, port);
}

/* ============================================================================================
 * Custom Event Preload Behavior / Load Character ssm Files.asm (onExitCss+0x34)
 * The sound banks of every character picked on the CSS (the event preload is off, see gmevent.c).
 * ============================================================================================ */
void mu_tmce_ev_css_load_ssm(CSSData* css)
{
    u64 mask = 0;
    int i;

    for (i = 0; i < 6; i++) {
        mask |= lbAudioAx_80026E84((CharacterKind) (s8) css->vs.start.players[i].ckind);
    }
    if (has_target()) {   /* the CPU may have no door */
        PlayerInitData last;
        mask |= lbAudioAx_80026E84(target_cpu(css, &last)->ckind);
    }
    lbAudioAx_80026F2C(20);
    lbAudioAx_8002702C(4, mask);
    lbAudioAx_80027168();
}

/* ============================================================================================
 * CSS and SSS / Backup HMN And CPU Choices / Backup Event CPU.asm (onExitCss+0x48)
 * In place of gm_801B0730: the human's choice into TM-CE's backup and into the event data (as
 * vanilla does), the CPU's into TM-CE's backup.
 * ============================================================================================ */
void mu_tmce_ev_css_backup(CSSData* css, struct EventData* ev)
{
    VsModeData* bak = ev_backup();

    gm_801B0730(css, &bak->start.players[0].ckind, NULL, &bak->start.players[0].color,
                &bak->start.players[0].nametag, NULL);
    gm_801B0730(css, &ev->x2, NULL, &ev->x3, &ev->nametag, NULL);
    if (css->match_type == VS_MELEE) {   /* the four doors: kept apart from the one CPU of the other events */
        int page;
        const int event = group_at(&page);
        int i;
        if (event < 0 || group_pair || mu_lobby_event_here()) {   /* (a room's doors are its players') */
            return;
        }
        for (i = 0; i < 4; i++) {
            const PlayerInitData* p = &css->vs.start.players[i];
            group_last[page][event][i] = *p;
            if (mu_tmce_ev_has_cpu() && p->slot_type == Gm_PKind_Cpu && p->ckind < ChKind_None) {
                bak->start.players[1].ckind = p->ckind;
                bak->start.players[1].color = p->color;
            }
        }
        group_have[page][event] = 1;
        return;
    }
    gm_801B07E8(css, &bak->start.players[1].ckind, NULL, (s8*) &bak->start.players[1].color,
                (s8*) &bak->start.players[1].nametag, NULL);
}

/* ============================================================================================
 * CSS and SSS / Load SSS For Certain Events.asm (onExitCss+0x58)
 * An event without a fixed stage goes to the SSS (state 2 of the table below) after the CSS.
 * ============================================================================================ */
void mu_tmce_ev_css_exit_sss(void)
{
    /* (a lobby room's players meet there: the match connects on that screen) */
    if (tmce_eventMenu_GetIsSelectStage(mu_tmce_event_page(), ev_id()) || mu_lobby_event_here()) {
        gm_SetNextGameModeStateId(2);
    }
}

/* ============================================================================================
 * Custom Event Code - Rewrite.asm, lines 1-20 (onEnterVs+0x3B8)
 * An event with a file of its own is a C event: EventInit sets the match up and onEnterVs skips to
 * its end (0x801BB738). Otherwise it is one of the original events: the legacy prologue.
 * ============================================================================================ */
int mu_tmce_ev_enter_vs(StartMeleeData* md, int event_id, struct gm_804D6900_t** level_slot)
{
    int page = mu_tmce_event_page();
    int i;

    if (tmce_eventMenu_GetEventFile(page, event_id) != NULL) {
        tmce_eventMenu_EventInit(page, event_id, md);
        /* The Lab's recording is a part of a replay: the match starts as the replay's (shim/mu_lab_part.c). */
        mu_lab_part_arm(page == 1 && event_id == 0 && mu_tmce_onload_slot == -1 ? mu_tmce_onload_fileno : -1);
        return 1;
    }
    mu_tmce_menu_only(-1);
    mu_tmce_ev_apart_set(0);
    /* onEnterVs builds only the level's own players (two here) and marks the rest unused, so the other slots keep what
     * the last Event match on this PC left in them: a C event leaves 1 stock in all six (EventInit), nothing leaves 0.
     * mu_tmce_ev_legacy_players copies such a slot into every free port, the match gives the port those stocks, and the
     * online checksum counts every port's: two PCs with different pasts disagreed from the first frame. */
    for (i = 1; i < 6; i++) {
        gm_SetupPlayerDefaults(&md->players[i]);
    }
    mu_tmce_legacy_enter_vs(md, page, event_id, level_slot);
    legacy_held = 0xF;
    legacy_new = 6;
    md->rules.check_for_pauser_override = legacy_pauser;
    return 0;
}

/* ============================================================================================
 * A+B to Reset Event / Check for Reset on LRAStart.asm (onExitVs+0xEC) and
 * Check for Reset on Game End.asm (onExitVs+0x2E0): A and B held on any controller (index 4 is
 * all of them) restarts the event instead of going back to the menu.
 * ============================================================================================ */
int mu_tmce_ev_ab_reset(void)
{
    u32 held = (u32) gm_GetButtonsPressed(4);
    return (held & HSD_PAD_A) && (held & HSD_PAD_B);
}

/* ============================================================================================
 * CSS and SSS / Add SSS To Event Match Scene List.asm (runGameMode+0x11C)
 * The console overwrites the event mode's scene list pointer (0x803DB010) with a CSS / match / SSS
 * list and the main menu's (0x803DAE44) with a main menu / credits list. Natively the two tables
 * below take the vanilla entries and add the new state, and the mode table points at them while
 * TM-CE is on (and back at the vanilla ones when it is not).
 * ============================================================================================ */

/* the SSS state's own data: on the console the SSS reads and writes the event's CSS data through
 * the SSS layout, which natively is not the CSS layout (CSSData's KO pointer is 8 bytes), so the
 * choices are carried across instead */
static SSSData ev_sss_data;

static CSSData* ev_css_data(void)
{
    return gm_Mode_Event_States[0].info.enter_data;
}

/* gm_801B1EB8, the training mode's SSS enter, which the console's list points at */
static void ev_sss_on_enter(GameModeState* state)
{
    SSSData* sss = state->info.enter_data;
    sss->vs = ev_css_data()->vs;
    sss->x1 = 0;
    sss->force_stage_id = -1;
    sss->unk_stage = 0;
}

/* Where port i's player is among a connected match's players. The netplay numbers the people first and Phillip last, so
 * with a CPU, Phillip or a free port between them that is not the port itself (ports 1 and 3 are its first two). */
static int ev_net_index(const MuLobbyInfo* r, int i)
{
    int k;
    for (k = 0; k < 4 && r->net_map; k++) {
        if (r->net_port[k] == i) {
            return k;
        }
    }
    return i;
}

void mu_tmce_ev_room_setup(MuEventOnline* e, const MuLobbyInfo* r, const PlayerInitData* players)
{
    int i;
    memset(e, 0, sizeof *e);
    e->page = r->event / 100;
    e->event = r->event % 100;
    e->opener = mu_lobby_event_opener(r);
    e->stage = r->stage;
    for (i = 0; i < 4; i++) {
        const MuLobbyPortInfo* port = &r->port[i];
        MuEventDoor* d = &e->door[i];
        d->kind = -1;
        if (i < r->ports && port->kind == 1) {   /* (Random was drawn by the match's own setup) */
            const PlayerInitData* p = &players[ev_net_index(r, i)];
            d->kind = 0;
            d->character = p->ckind;
            d->costume = p->color;
        } else if (i < r->ports && port->kind == 2 && port->character >= 0) {
            d->kind = 1;
            d->character = port->character;
            d->costume = port->costume;
            d->cpu_level = port->cpu_level != 0 ? port->cpu_level : 9;
        }
        if (d->kind >= 0) {
            OSReport("event room: port %d: %s, character %d costume %d\n", i + 1, d->kind == 1 ? "a CPU" : "a player",
                     d->character, d->costume);
        }
    }
}

/* A lobby room's match of this event begins: the netplay is armed when more than one PC plays (mn/mnstagesel.c). */
static void ev_room_start(const SSSData* sss)
{
    MuLobbyInfo r;
    MuEventOnline e;
    if (!mu_lobby_info(&r)) {
        return;
    }
    mu_ev_online_room(&r);
    if (r.net != 2) {
        return;
    }
    mu_tmce_ev_room_setup(&e, &r, sss->vs.start.players);
    mu_ev_online_go(&e);
}

/* SSS_SceneDecide: back to the CSS, or on to the match */
static void ev_sss_on_exit(GameModeState* state)
{
    SSSData* sss = state->info.exit_data;
    /* Practising from a lobby (shim/mu_practice.c): called back, or B with no character select before this. */
    if (mu_practice_called() || (sss->start_game == 0 && mu_practice_sss_back())) {
        gm_ChangeGameModeAfterCurrentScene(mu_practice_leave(GM_MENU));
        return;
    }
    if (sss->start_game == 0) {
        gm_SetNextGameModeStateId(0);
        return;
    }
    ev_css_data()->vs = sss->vs;
    if (mu_lobby_event_here()) {
        ev_room_start(sss);
    }
    gm_SetNextGameModeStateId(1);
}

/* Credits_SceneDecide stores 0 as the next minor, which the state machine has already cleared on
 * the way in: back to the main menu (the first state) */
static void ev_credits_on_exit(GameModeState* state)
{
    (void) state;
}

static GameModeState ev_event_states[4];
static GameModeState ev_menu_states[3];
static GameModeState* ev_event_vanilla;
static GameModeState* ev_menu_vanilla;
static int ev_swapped;

static GameMode* ev_find_mode(u8 kind)
{
    GameMode* m;
    for (m = gm_GetAllGameModes(); m->kind != GM_COUNT; m++) {
        if (m->kind == kind) {
            return m;
        }
    }
    return NULL;
}

void mu_tmce_ev_scene_lists(int active)
{
    GameMode* event;
    GameMode* menu;

    if (!active == !ev_swapped) {
        return; /* nothing to change (with TM-CE never on: always this) */
    }
    event = ev_find_mode(GM_EVENT);
    menu = ev_find_mode(GM_MENU);
    if (event == NULL || menu == NULL) {
        return;
    }
    if (!active) {
        event->states = ev_event_vanilla;
        menu->states = ev_menu_vanilla;
        ev_swapped = 0;
        return;
    }
    ev_event_vanilla = event->states;
    ev_menu_vanilla = menu->states;

    /* Event: CSS (0), In-Match (1), SSS (2) */
    ev_event_states[0] = ev_event_vanilla[0];
    ev_event_states[1] = ev_event_vanilla[1];
    ev_event_states[2].id = 2;
    ev_event_states[2].preload = lbDvdPreload_3;
    ev_event_states[2].flags = 0;
    ev_event_states[2].on_enter = ev_sss_on_enter;
    ev_event_states[2].on_exit = ev_sss_on_exit;
    ev_event_states[2].info.scene_kind = GS_SSS;
    ev_event_states[2].info.enter_data = &ev_sss_data;
    ev_event_states[2].info.exit_data = &ev_sss_data;
    ev_event_states[3].id = (u8) -1;

    /* MainMenu (0), Credits (1) */
    ev_menu_states[0] = ev_menu_vanilla[0];
    ev_menu_states[1].id = 1;
    ev_menu_states[1].preload = lbDvdPreload_3;
    ev_menu_states[1].flags = 0;
    ev_menu_states[1].on_enter = NULL;
    ev_menu_states[1].on_exit = ev_credits_on_exit;
    ev_menu_states[1].info.scene_kind = GS_STAFFROLL;
    ev_menu_states[1].info.enter_data = NULL;
    ev_menu_states[1].info.exit_data = NULL;
    ev_menu_states[2].id = (u8) -1;

    event->states = ev_event_states;
    menu->states = ev_menu_states;
    ev_swapped = 1;
}

/* ============================================================================================
 * CSS and SSS / Display Event Name on CSS.asm (mnCharSel_802640A0+0x464)
 * ============================================================================================ */
void mu_tmce_ev_css_event_name(void)
{
    HSD_Text* text;
    char* name;
    int line;

    if (gm_GetCurrentGameMode() != GM_EVENT) {
        return;
    }
    name = tmce_eventMenu_GetEventName(mu_tmce_event_page(), ev_id());
    if (name == NULL) {
        return;
    }
    text = HSD_SisLib_803A6754(0, 0);
    text->default_kerning = 1;   /* tight spacing */
    text->default_alignment = 1; /* centered on x */
    text->font_size.x = 0.1f;
    text->font_size.y = 0.1f;
    line = HSD_SisLib_803A6B98(text, 38.0f, -245.0f, "%s", name);
    HSD_SisLib_803A7548(text, line, 0.65f, 0.65f);
}

/* ============================================================================================
 * CSS and SSS / Toggle CSS Icon Vibibility.asm (mnCharSel_802640A0+0x4D8)
 * A proc after the CSS's own shows only the icons the event allows: the human list while the P1
 * hand is free or holds the P1 puck, the CPU list while it holds the CPU puck. With a human list,
 * P1 starts undecided.
 * ============================================================================================ */
static void ev_css_icon_proc(HSD_GObj* gobj)
{
    TmceAllowedCharacters* allowed = *(TmceAllowedCharacters**) gobj->user_data;
    unsigned char hand;
    unsigned char puck;
    int mask;
    int i;

    mu_tmce_css_cursor0(&hand, &puck);
    if (hand != 1 || puck == 0) {
        mask = allowed->hmn;
    } else if (puck == 1) {
        mask = allowed->cpu;
    } else {
        return;
    }
    for (i = 24; i >= 0; i--) {
        mu_tmce_css_icon_show(i, (mask >> i) & 1);
    }
}

void mu_tmce_ev_css_icons_init(CSSData* css)
{
    HSD_GObj* gobj;
    TmceAllowedCharacters** data;
    TmceAllowedCharacters* allowed;
    int chosen;

    if (gm_GetCurrentGameMode() != GM_EVENT) {
        return;
    }
    gobj = GObj_Create(4, 5, 0);
    data = HSD_MemAlloc(sizeof(*data));
    GObj_InitUserData(gobj, 14, HSD_Free, data);
    HSD_GObj_SetupProc(gobj, ev_css_icon_proc, 2); /* after the CSS's input proc */

    allowed = tmce_eventMenu_GetEventCharList(ev_id(), mu_tmce_event_page());
    *data = allowed;
    chosen = ev_chosen;
    ev_chosen = -1;
    if (allowed->hmn == -1) {
        return;
    }
    if (chosen >= 0 && css->unk_0x0 >= 1 && css->unk_0x0 <= 6 && css->vs.start.players[css->unk_0x0 - 1].ckind == chosen) {
        return;   /* chosen in the Characters tab (shim/mu_event_menu.c) */
    }
    /* Make P1 Undecided: the player in control of the CSS (1-based) */
    if (css->unk_0x0 >= 1 && css->unk_0x0 <= 6) {
        css->vs.start.players[css->unk_0x0 - 1].ckind = ChKind_None;
    }
}

/* ============================================================================================
 * CSS and SSS / Overwrite VS Text.asm (mnCharSel_802640A0+0x2274)
 * In event mode the rules text (mnCharSel_8025BD30) is left empty.
 * ============================================================================================ */
int mu_tmce_ev_css_vs_text(void)
{
    if (gm_GetCurrentGameMode() != GM_EVENT) {
        return 0;
    }
    HSD_SisLib_803A6530(0, 0x4A, 0);
    HSD_SisLib_803A660C(0, 0x4A, 0);
    return 1;
}

/* ============================================================================================
 * Hooks/OnCSSLoad.asm (mnCharSel_802640A0+0x2770)
 * An event with a CSS file of its own (the lab's TM/labCSS.dat) runs its cssFunction.
 * ============================================================================================ */
void mu_tmce_ev_css_on_load(void)
{
    void (*css_function)(HSD_Archive*) = NULL;
    HSD_Archive* archive;
    char* file;

    if (gm_GetCurrentGameMode() != GM_EVENT) {
        return;
    }
    file = tmce_eventMenu_GetCSSFile(mu_tmce_event_page(), ev_id());
    if (file == NULL) {
        return;
    }
    archive = MEX_LoadRelArchive(file, &css_function, (char*) "cssFunction");
    if (css_function != NULL) {
        css_function(archive);
    }
}
