#ifndef FC_ACTOR_CALLBACKS_H
#define FC_ACTOR_CALLBACKS_H
#include "actor_catalog.h"
#include "platform/records.h"

#include "gameplay/combat/native_health.h"

/* A hit lives through synchronous dispatch, including forwarding to a
   parent. Its source is a live actor key. Area damage is unsigned and
   may filter by team. Direct impacts use signed halfword damage. */
typedef struct {
    uint32_t id,source;
    uint16_t amount;
    uint8_t flags;
} FcDamagePacket;

typedef struct {
    uint32_t id,source;
    uint16_t amount;
    uint8_t kind;
} FcActorImpact;

/* A Cact load borrows its resolved resource keys for the duration of
   initialization. A scheduled Csac order keeps a live four-word request
   in mission storage, so every observer reads the fields when needed. */
typedef struct {
    enum FcActorHandler target;
    uint32_t references,definition,hooks;
} FcActorSetup;

typedef struct {
    uint32_t method,actor,argument,extra;
    union {
        const FcDamagePacket *packet;
        const FcActorImpact *impact;
        const struct FcActorRequest *request;
        /* Synchronous tick only. The broadcast owns this state. */
        struct FcFieldRelease *field_release;
    };
    const FcActorSetup *setup;
} FcActorMessage;

static inline uint32_t fc_actor_definition(FcActorMessage message) {
    return message.setup?message.setup->definition:fc_get_u32(message.argument+8);
}

static inline uint32_t fc_actor_references(FcActorMessage message) {
    return message.setup?message.setup->references:fc_get_u32(message.argument+4);
}

static inline uint32_t fc_actor_hooks(FcActorMessage message) {
    return message.setup?message.setup->hooks:fc_get_u32(message.argument+12);
}

static inline FcActorMessage fc_actor_message(uint32_t method,uint32_t actor,
                                               uint32_t argument,uint32_t extra) {
    return (FcActorMessage){.method=method,.actor=actor,.argument=argument,.extra=extra};
}

static inline FcActorMessage fc_init_message(uint32_t actor,const struct FcActorRequest *request) {
    return (FcActorMessage){.method=FC_ACTOR_INIT_METHOD,.actor=actor,.request=request};
}

static inline FcActorMessage fc_packet_message(uint32_t actor,const FcDamagePacket *packet) {
    return (FcActorMessage){.method=FC_HIT_PACKET,.actor=actor,.packet=packet};
}

static inline FcActorMessage fc_impact_message(uint32_t actor,const FcActorImpact *impact,uint32_t extra) {
    return (FcActorMessage){.method=FC_HIT_IMPACT,.actor=actor,.impact=impact,.extra=extra};
}

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message);
uint32_t fc_common_actor_method(FcActorMessage message);
#define FC_DECLARE_METHOD(kind,function) uint32_t function(FcActorMessage message);
#define FC_PROJECTILE_METHOD(kind,function)
FC_ACTOR_HANDLERS(FC_DECLARE_METHOD,FC_PROJECTILE_METHOD)
#undef FC_PROJECTILE_METHOD
uint32_t fc_projectile_method(enum FcActorHandler target,FcActorMessage message);
#undef FC_DECLARE_METHOD

enum FcActorHandler fc_actor_handler(uint32_t actor_class);

/* Factory requests can bypass the catalog. A linked model is a separate
   case where the parent supplies the descriptor in build_base. */
static inline enum FcActorHandler fc_constructed_handler(unsigned actor_class) {
    switch (actor_class) {
    case FC_CLASS_SHOT: return FC_ACTOR_SHOT;
    case FC_CLASS_BREAKUP: return FC_ACTOR_BREAKUP;
    case FC_CLASS_SPLIT: return FC_ACTOR_SPLIT;
    case FC_CLASS_MINE: return FC_ACTOR_MINE;
    case FC_CLASS_PLAYER_PROXY: return FC_ACTOR_PLAYER_PROXY;
    case FC_CLASS_COMPOUND_PART: return FC_ACTOR_COMPOUND_PART;
    case FC_CLASS_REMAINS: return FC_ACTOR_REMAINS;
    default: return FC_ACTOR_NONE;
    }
}
#endif
