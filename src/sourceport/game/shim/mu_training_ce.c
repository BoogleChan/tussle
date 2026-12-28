/* Training CE (slippi-crt-recomp): UnclePunch's Training Mode Community Edition, rewritten as native code.
 * The 1P menu's Training CE row (mn/mnmain.c) goes into Melee's Training with this mode on; Training's match
 * (gm/gmtrainingmode.c) runs the Training Lab's features from here, called at the top of each engine frame
 * (gm/gmscene.c, after the online and replay hooks).
 *
 * The Lab so far: savestates, as TM-CE 1.4's Lab has them. D-pad Right held for 10 frames saves the match's
 * state (then nothing for 30 frames), D-pad Left loads it, on any controller. The state is the host's: the same
 * spans a rollback snapshot covers (MuHostApi::lab_state, source_host.cpp), so it is the whole game exactly.
 * It lasts until Training's match ends. */
#include <string.h>
#include <dolphin/os.h>
#include <dolphin/pad.h>
#include <sysdolphin/baselib/controller.h>
#include "mu_native.h"
#include "mu_lab_part.h"
#include "mu_event_online.h"

void mu_alarms_hold(void);
void mu_alarms_release(void);

enum { TCE_SAVE_FRAMES = 10, TCE_LOCKOUT_FRAMES = 30 };

/* All left out of the snapshots (MU_EXCLUSIONS below): a load must not undo them. */
static int tce_on;            /* the 1P menu's Training CE row chose this Training */
static int tce_match;         /* Training's match is running, in Training CE */
static int tce_saved;         /* a state is saved in this match */
static int tce_save_held[4];  /* frames D-pad Right has been held, per controller */
static int tce_lockout;       /* frames before the D-pad is read again (after a save) */

/* The host's call (shim/mu_training_ce_host.c: the host's headers and the decomp's controller header don't mix).
 * Its ops: 0 forget, 1 save, 2 load (MuHostApi::lab_state, MU_LAB_STATE_*). */
int mu_training_ce_host(int op);
#define tce_lab_state mu_training_ce_host

void mu_training_ce_set(int on)
{
    tce_on = on;
}

int mu_training_ce_on(void)
{
    return tce_on;
}

void mu_training_ce_match(int entering)
{
    if (!entering && tce_saved) {
        tce_lab_state(0);
    }
    tce_match = entering && tce_on;
    tce_saved = 0;
    tce_lockout = 0;
    memset(tce_save_held, 0, sizeof tce_save_held);
    if (tce_match) {
        OSReport("training ce: the Lab: hold D-pad Right to save a state, D-pad Left to load it\n");
    }
}

void mu_training_ce_frame_begin(void)
{
    int port;
    mu_lab_part_frame_begin();
    mu_ev_online_frame();
    mu_contest_frame();
    mu_contest_test();
    if (!tce_match) {
        return;
    }
    if (tce_lockout > 0) {
        tce_lockout--;
        return;
    }
    for (port = 0; port < 4; port++) {
        const HSD_PadStatus* pad = &HSD_PadMasterStatus[port];
        if (pad->err != 0) {
            continue;
        }
        if (pad->button & PAD_BUTTON_RIGHT) {
            if (++tce_save_held[port] == TCE_SAVE_FRAMES) {
                tce_save_held[port] = 0;
                tce_lockout = TCE_LOCKOUT_FRAMES;
                if (tce_lab_state(1)) {
                    tce_saved = 1;
                    OSReport("training ce: state saved\n");
                } else {
                    OSReport("training ce: the state could not be saved\n");
                }
                return;
            }
        } else {
            tce_save_held[port] = 0;
        }
        if ((pad->trigger & PAD_BUTTON_LEFT) && tce_saved) {
            int ok;
            mu_alarms_hold();   /* timers are hardware: they keep their schedule through a load */
            ok = tce_lab_state(2);
            mu_alarms_release();
            if (!ok) {
                OSReport("training ce: the state could not be loaded\n");
            }
            memset(tce_save_held, 0, sizeof tce_save_held);
            return;
        }
    }
}

MU_EXCLUSIONS(training_ce,
              MU_EXCLUDE(tce_on),
              MU_EXCLUDE(tce_match),
              MU_EXCLUDE(tce_saved),
              MU_EXCLUDE(tce_save_held),
              MU_EXCLUDE(tce_lockout))
