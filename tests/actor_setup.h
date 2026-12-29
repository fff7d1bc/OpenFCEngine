#ifndef FC_TEST_ACTOR_SETUP_H
#define FC_TEST_ACTOR_SETUP_H
#include "resources/actor_data.h"

/* Detached resource views for setup and weapon fixtures. */
typedef struct {
    uint32_t item,definition,bytes,references,count,order,bank;
} FcActorResource;
int fc_read_actor_resource(uint32_t item,FcActorResource *actor);
int fc_load_actor_data(const FcActorResource *actor,unsigned index);
#endif
