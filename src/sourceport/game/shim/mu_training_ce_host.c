/* Training CE (shim/mu_training_ce.c): the Lab's savestates, MuHostApi::lab_state (version 49). Apart from it
 * because the host's headers and the decomp's controller header each define ssize_t. */
#include "mu_shim.h"

int mu_training_ce_host(int op)
{
    return mu_host != NULL && mu_host->version >= 49 && mu_host->lab_state != NULL ? mu_host->lab_state(op) : 0;
}

/* TM-CE's event scores and played flags (training_ce/shim/mu_tmce_ess.c), MuHostApi::training_ce_record
 * (version 50): op 0 read (nonzero when played), 1 store *score, 2 set played. */
int mu_training_ce_record(int op, int slot, int* score)
{
    int32_t value = score != NULL ? *score : 0;
    int played = 0;
    if (mu_host != NULL && mu_host->version >= 50 && mu_host->training_ce_record != NULL) {
        played = mu_host->training_ce_record(op, slot, &value);
    }
    if (score != NULL) {
        *score = value;
    }
    return played;
}

/* The function at a console address (training_ce/shim/mu_tmce_console.c), MuHostApi::console_function (version 51). */
void* mu_training_ce_console_function(unsigned address)
{
    return mu_host != NULL && mu_host->version >= 51 && mu_host->console_function != NULL ? mu_host->console_function(address)
                                                                                        : NULL;
}
