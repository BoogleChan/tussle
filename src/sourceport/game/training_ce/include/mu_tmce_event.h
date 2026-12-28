/* Training Mode CE, native build: event mode and its CSS.
 *
 * On the console these are the PowerPC patches under ASM/training-mode/Custom Events (CSS and SSS,
 * Custom Event Preload Behavior, A+B to Reset Event, Choose Any Character for Events), the event
 * dispatch at the head of Custom Event Code - Rewrite.asm and Hooks/OnCSSLoad.asm (ledger:
 * run-source/tmce-port/ledger_T1_event.md). Natively each is a call from the decomp statement its
 * address lands on (gm/gmevent.c, mn/mncharsel.c, gm/gm_1A3F.c), and every call site checks
 * mu_tmce_active() first, so with TM-CE off nothing here runs.
 *
 * Bodies: sourceport/game/shim/mu_tmce_event.c.
 *
 * TM-CE: Training Mode - Community Edition, by UnclePunch and the TM-CE contributors. */
#ifndef MU_TMCE_EVENT_H
#define MU_TMCE_EVENT_H

struct CSSData;
struct StartMeleeData;
struct EventData;
struct gm_804D6900_t;
struct GameMode;

/* ---- gm/gmevent.c ---- */
/* onEnterCss: Load CSS + Preload CPU (returns the event's CSS type, the match_type for gm_801B06B0) */
unsigned char mu_tmce_ev_css_enter(struct CSSData* css);
/* onEnterCss: Restore Event CPU (in place of gm_801B06B0) */
void mu_tmce_ev_css_restore(struct CSSData* css, unsigned char css_type, unsigned char port);
/* the next select opens with this fighter chosen (shim/mu_event_menu.c) */
void mu_tmce_ev_css_choose(int ckind);
/* onExitCss: Load Character ssm Files */
void mu_tmce_ev_css_load_ssm(struct CSSData* css);
/* onExitCss: Backup Event CPU (in place of gm_801B0730) */
void mu_tmce_ev_css_backup(struct CSSData* css, struct EventData* ev);
/* Several players (docs/training-ce-multiplayer-2026-12-22.md): an event whose select has VS mode's four doors. */
/* 1 while an event's four-door select or match is this event's (the event mode, TM-CE on) */
int mu_tmce_ev_css_group(void);
/* That event, page * 100 + number, as a lobby's rooms name it; -1 on any other select. */
int mu_tmce_ev_code(void);
/* how many ports that select has (2 or 4), and how many CPUs can take one */
int mu_tmce_ev_css_ports(int* cpus);
/* the event starts with its opener alone (practising from a lobby skips the select) */
void mu_tmce_ev_group_alone(void);
/* the fewest fighters that select starts with */
int mu_tmce_ev_css_on_button(float x, float y);
int mu_tmce_ev_css_least(void);
float mu_tmce_ev_css_cut(void);
/* this match is a player and a CPU, not the doors' (until the next select): a recording to load, or practice's */
void mu_tmce_ev_group_pair(void);
int mu_tmce_ev_group_is_pair(void);
/* which port alone uses an event's menu and savestates (-1: every port), and whether this one may */
void mu_tmce_menu_only(int port);
int mu_tmce_menu_may(int port);
/* whether an event's players practise side by side, without touching each other (mu_tmce_ev_apart, mu_native.h) */
void mu_tmce_ev_apart_set(int on);
/* the events with a target: the fighter the others practise on (each frame), everyone's combo on it, its percent shown or
 * not, and whether the event has a CPU at all */
void mu_tmce_ev_target(int slot);
int mu_tmce_ev_combo_on(int slot);
void mu_tmce_ev_hud_hide(int slot, int hide);
int mu_tmce_ev_has_cpu(void);
/* onEnterVs, after an original event's players are made: the doors' players in their slots */
void mu_tmce_ev_legacy_players(struct StartMeleeData* md);
/* EventInit: the players of the four doors into the match's slots. How many. */
int mu_tmce_ev_group_players(void* match_players);
/* onExitCss: Load SSS For Certain Events */
void mu_tmce_ev_css_exit_sss(void);
/* onEnterVs: Custom Event Code - Rewrite prologue. 1 = a C event was set up (skip to the end of
 * onEnterVs), 0 = an original event (the legacy prologue ran, onEnterVs carries on). */
int mu_tmce_ev_enter_vs(struct StartMeleeData* md, int event_id, struct gm_804D6900_t** level_slot);
/* onExitVs: A+B to Reset Event (1 = A and B held: take the retry path) */
int mu_tmce_ev_ab_reset(void);
/* gm_801BEB8C: Custom Event Highscore Types (body in shim/mu_tmce_ess.c) */
unsigned char mu_tmce_ess_score_type(unsigned char event_id);

/* ---- gm/gm_1A3F.c runGameMode: Add SSS To Event Match Scene List ---- */
/* active: install the event mode's CSS/match/SSS table and the main menu's credits minor;
 * otherwise put the vanilla tables back if they were swapped */
void mu_tmce_ev_scene_lists(int active);

/* ---- mn/mncharsel.c mnCharSel_802640A0 ---- */
void mu_tmce_ev_css_event_name(void);                  /* Display Event Name on CSS */
void mu_tmce_ev_css_icons_init(struct CSSData* css);   /* Toggle CSS Icon Visibility */
int mu_tmce_ev_css_vs_text(void);                      /* Overwrite VS Text (1 = done, skip 8025BD30) */
void mu_tmce_ev_css_on_load(void);                     /* Hooks/OnCSSLoad.asm */

/* mn/mncharsel.c gives the shim the CSS state the icon toggle reads (file-private there) */
void mu_tmce_css_cursor0(unsigned char* hand_state, unsigned char* held_puck);
void mu_tmce_css_icon_show(int icon, int visible);

#endif
