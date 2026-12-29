#ifndef FC_TEST_ACTOR_FACTORY_H
#define FC_TEST_ACTOR_FACTORY_H
#include "gameplay/actors/actor_factory.h"

/* NULL keeps the real constructor or socket lookup. */
void fc_test_factory(uint32_t (*create)(const FcActorRequest *),
                     void (*socket)(uint32_t, uint32_t, void *));
void fc_initialize_actor(FcActorMessage message);
uint32_t fc_attach_player_proxy(uint32_t owner);
void fc_test_initialize_child(uint32_t actor,const FcActorRequest *request);
void fc_initialize_link(FcActorMessage message);
uint32_t fc_create_part(uint32_t owner,uint32_t definition,unsigned index,
                        uint32_t model_slot,int squad);
#endif
