/* Training CE's event menu in the place of its event select, which stood on Event Match's page (shim/mu_event_menu.c,
 * docs/event-menu-2026-12-24.md). SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_EVENT_MENU_H
#define MU_EVENT_MENU_H
struct HSD_JObj;

/* From mn/mnevent.c, when Event Match's page would open with Training CE on; first_time: from a menu, not from a match.
 * 0: this disc's pictures aren't the ones expected, and the page is Event Match's. */
int mu_event_menu_open(int event, int first_time);
/* From mn/mnmain.c. */
void mu_event_menu_scene(void);                /* the menus begin: nothing of an earlier visit is left */
void mu_event_panel(struct HSD_JObj* panel);   /* the menu's frame, after its animation */
#endif
