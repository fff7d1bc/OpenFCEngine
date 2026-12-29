#ifndef FC_NATIVE_SCHEDSVC_H
#define FC_NATIVE_SCHEDSVC_H
#include <stdint.h>
#include "gameplay/combat/native_health.h"

/* Set after the ordered actor has joined the roster. A sweep must
   account for its order before it releases the actor's own resources. */
enum { FC_ACTOR_ORDERED=0x10000000u };

enum { FC_PAIR_NEAREST_METHOD=13 };

#endif
