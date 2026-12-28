/* Training Mode CE, native build: the Event Select Screen (TM-CE's "Event Select Screen" patches,
 * hand-written in shim/mu_tmce_ess.c). Every call is made only while mu_tmce_active().
 *
 * TM-CE: Training Mode - Community Edition, by UnclePunch and the TM-CE contributors. */
#ifndef MU_TMCE_ESS_H
#define MU_TMCE_ESS_H

#include <Runtime/platform.h>
#include <sysdolphin/baselib/forward.h>

struct MnEventData;

/* mn/mnevent.c */
s32 mu_tmce_ess_last_scroll(void);
bool mu_tmce_ess_short_page(struct MnEventData* data, s32 event_idx);
bool mu_tmce_ess_skip_row(struct MnEventData* data, s32 idx, s32 event_id);
void mu_tmce_ess_event_name(struct MnEventData* data, s32 idx, s32 event_id, f32 x, f32 y);
void mu_tmce_ess_description(struct MnEventData* data);
void mu_tmce_ess_page_arrows(void);
bool mu_tmce_ess_button_actions(HSD_GObj* ess_gobj);
bool mu_tmce_ess_jump_down(struct MnEventData* data);
bool mu_tmce_ess_jump_up(struct MnEventData* data);
void mu_tmce_ess_cursor_to_row(HSD_GObj* ess_gobj);
bool mu_tmce_ess_down_blocked(struct MnEventData* data);
void mu_tmce_ess_create_page_texts(void);
void mu_tmce_ess_remove_page_texts(void);

/* Training CE's own event menu (shim/mu_event_menu.c), which stands in for the screen above */
char* tmce_eventMenu_GetEventName(int page, int event);
char* tmce_eventMenu_GetEventDescription(int page, int event);
char* tmce_eventMenu_GetTMVersLong(void);
void mu_tmce_ess_triggers(int* left, int* right);   /* pressed this frame: a click, or pushed far enough */
void mu_tmce_ess_open_displays(int event);          /* the menu's think must stop: it is freed */
void mu_tmce_ess_open_help(void);
bool mu_tmce_ess_help_step(void);                   /* true while Help is up, or was until this press */

/* mn/mnmain.c, mn/mnevent.c */
#define MN_TCE_SLOT 5   /* 1P > Training CE, after Training */
void mu_tmce_ess_event_texture(HSD_Archive* archive, bool shown);

/* gm/gmmain_lib.c */
s32 mu_tmce_ess_load_score(s32 event);
void mu_tmce_ess_save_score(s32 event, s32 score);
bool mu_tmce_ess_played(s32 event);
void mu_tmce_ess_set_played(s32 event);

/* gm/gmevent.c gm_801BEB8C (main session) */
u8 mu_tmce_ess_score_type(u8 event);

#endif
