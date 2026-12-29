#ifndef FC_ACTOR_IDENTITY_H
#define FC_ACTOR_IDENTITY_H
#include "rewrite_actor_layout.h"
#include "platform/records.h"

/* A stored actor key can survive retirement or slot reuse. Compare all
   32 bits of the saved identity, including tags. Roster eligibility and
   what to do with a stale link belong to the caller. */
enum FcActorLink { FC_ACTOR_LINK_EMPTY, FC_ACTOR_LINK_MATCH, FC_ACTOR_LINK_STALE };

/* Use a value when the caller already sampled the saved identity. */
static inline enum FcActorLink fc_actor_link_id(uint32_t actor,uint32_t saved_id) {
    if (!actor) return FC_ACTOR_LINK_EMPTY;
    return fc_get_u32(actor+PC_ACTOR_ID)==saved_id?FC_ACTOR_LINK_MATCH:FC_ACTOR_LINK_STALE;
}

/* Some records keep the ID before the key and some keep it after.
   An empty link needs neither a live record nor a readable ID field. */
static inline enum FcActorLink fc_actor_link(uint32_t actor,uint32_t saved_id_field) {
    if (!actor) return FC_ACTOR_LINK_EMPTY;
    return fc_actor_link_id(actor,fc_get_u32(saved_id_field));
}

/* For links that publish the key first. Sample the identity after
   that write, and preserve the previous ID on a miss. */
static inline void fc_store_actor_link(uint32_t key_field,uint32_t id_field,uint32_t actor) {
    fc_set_u32(key_field,actor);
    if (actor) fc_set_u32(id_field,fc_get_u32(actor+PC_ACTOR_ID));
}
#endif
