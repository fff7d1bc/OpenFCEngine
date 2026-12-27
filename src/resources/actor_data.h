#ifndef FC_ACTOR_DATA_H
#define FC_ACTOR_DATA_H
#include "mission_catalogue.h"

/* The class selects a setup handler. It consumes the original resource
   after registration, including when malformed input aborts the visit. */
int fc_load_actor_data(const FcActorResource *actor,unsigned index);
int fc_load_effect_batch(uint32_t item);
#endif
