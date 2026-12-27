#ifndef FC_ACTOR_FACTORY_H
#define FC_ACTOR_FACTORY_H

#include "actor_callbacks.h"

/* Runtime children are made synchronously. These fields are ordinary
   values, separate from the packed descriptors in mission records. */
typedef struct {
    uint32_t position[3],flags;
    uint16_t number,health,damage;
    uint8_t kind,team,group,marker,damage_kind,bands,channel;
    uint8_t u_shift,v_shift;
} FcActorSeed;

typedef struct {
    uint32_t parent,model_slot,speed;
    int16_t heading;
    uint8_t socket,flags;
} FcPartStart;

typedef struct FcActorRequest {
    enum FcActorHandler target;
    FcActorSeed seed;
    union {
        uint32_t proxy_owner;
        const struct FcProjectileStart *projectile;
        const struct FcBreakupStart *breakup;
        struct { uint32_t model,pose; } wreck;
        FcPartStart part;
        /* The child shares the parent's live descriptor. Snapshot only
           the resource slots, which can later be rebound by the owner. */
        struct { uint32_t definition,model_slot,remains_slot; } link;
    };
} FcActorRequest;

uint32_t fc_create_setup_actor(const FcActorSetup *setup);
void fc_initialize_actor(FcActorMessage message);
uint32_t fc_create_local_actor(const FcActorRequest *request);
void fc_initialize_local_actor(uint32_t actor,const FcActorRequest *request);
uint32_t fc_attach_player_proxy(uint32_t owner);
uint32_t fc_create_remains(uint32_t actor);
uint32_t fc_create_part(uint32_t owner,uint32_t definition,unsigned index,
                        uint32_t model_slot,int squad);

void fc_initialize_proxy(uint32_t actor,const FcActorRequest *request);
void fc_initialize_remains(uint32_t actor,const FcActorRequest *request);
void fc_initialize_part(uint32_t actor,const FcActorRequest *request);
void fc_initialize_link(FcActorMessage message);
#endif
