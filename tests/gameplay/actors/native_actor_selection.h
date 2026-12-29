/* The selected array drives gameplay in both camera modes. Its order is
   roster order. Overflow narrows the range and repeats the whole pass. */
#ifndef FC_NATIVE_ACTOR_SELECTION_H
#define FC_NATIVE_ACTOR_SELECTION_H
#include "actor_class.h"
#include "gameplay/combat/native_health.h"

enum FcSelectionView { FC_ONE_CENTER, FC_TWO_CENTERS };
enum {
    FC_SELECTION_NORMAL=200, FC_SELECTION_PAIRED=254, FC_SELECTION_EXTENDED=300,
    FC_SELECTION_RADIUS=0x38000, FC_SELECTION_STEP=0x4000, FC_SELECTION_STOP=0x20000,
    FC_SELECTION_NEAR=0x22000, FC_SELECTION_INTERVAL=300,
    FC_ACTOR_FORCE_ACTIVE=8, FC_ACTOR_PERIODIC=0x00100000, FC_ACTOR_SELECTED=0x20000000
};

/* A roster broadcast includes negative identities. Updates and inbox
   processing on the selected array require a positive identity. */
static inline int fc_roster_member(uint32_t id) {
    return id!=0;
}
static inline int fc_active_identity(uint32_t id) {
    return id && id<=INT32_MAX;
}
#endif
