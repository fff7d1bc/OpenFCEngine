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

static inline void fc_field_before_actor(FcFieldRelease *release,enum FcActorHandler kind,
                                         FcActorMessage *message) {
    switch (kind) {
    case FC_ACTOR_RIG:
        *release=(FcFieldRelease){FC_RELEASE_FREE,FC_RELEASE_STOP};
        message->field_release=release;
        break;
    case FC_ACTOR_FLIGHT:
        release->x=FC_RELEASE_STEP;
        break;
    case FC_ACTOR_ANIMATED:
    case FC_ACTOR_FORCE:
        message->field_release=release;
        break;
    default: break;
    }
}

/* Only a stand-alone vehicle updates both limits. Patrols share its
   route follower but their bounds update has no such effect. */
static inline void fc_field_after_vehicle(FcFieldRelease *release,uint32_t changes) {
    if (release)
        *release=(FcFieldRelease){FC_RELEASE_FREE,changes?FC_RELEASE_FREE:FC_RELEASE_STEP};
}
#endif
