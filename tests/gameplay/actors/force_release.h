#ifndef FC_FORCE_RELEASE_H
#define FC_FORCE_RELEASE_H
#include "actor_callbacks.h"

/* When a pilot leaves hover inside a field, there is no new separation
   vector. The original game still limited the residual impulse using
   values left by earlier actors in this update. The order can change
   movement and later hits. Record just the observed horizontal limits,
   local to one pass over the active list. */
enum FcReleaseLimit { FC_RELEASE_FREE, FC_RELEASE_STOP, FC_RELEASE_ONE, FC_RELEASE_STEP };
typedef struct FcFieldRelease {
    enum FcReleaseLimit x,z;
} FcFieldRelease;

#endif
