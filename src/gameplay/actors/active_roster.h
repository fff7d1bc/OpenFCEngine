#ifndef FC_ACTIVE_ROSTER_H
#define FC_ACTIVE_ROSTER_H
#include "native_actor_selection.h"

enum { PC_SELECTION_DEADLINE=0x4a2a9c };

/* Select simulation participants once per update, before queued messages.
   Screen aspect ratio and renderer choice have no part in this decision. */
void fc_select_roster(enum FcSelectionView view);
#endif
