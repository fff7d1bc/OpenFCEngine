#ifndef FC_ACTIVE_ROSTER_H
#define FC_ACTIVE_ROSTER_H
#include "native_actor_selection.h"

void fc_reset_actor_schedule(void);

/* Advance script timers, select participants, process commands and tick.
   After both views and spawns, run scheduled rules before the sweep. */
void fc_begin_actor_update(enum FcSelectionView view);
void fc_finish_actor_update(void);

/* Standalone checks can also run individual steps in isolation. */
void fc_select_roster(enum FcSelectionView view);
#endif
