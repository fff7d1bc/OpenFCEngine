#ifndef FC_MISSION_CATALOGUE_H
#define FC_MISSION_CATALOGUE_H
#include <stdint.h>

void fc_reset_resource_queue(void);
void fc_poll_resource_queue(void);
uint32_t fc_take_resource(void);
void fc_reject_resource_queue(void);

void fc_load_sprite_sequence(uint32_t resource);
void fc_load_route_graph(uint32_t resource);
/* Cact and Csac share a tACT definition and optional aRSL references.
   The definition includes the ID word preceding its class byte. */
typedef struct {
    uint32_t item,definition,bytes,references,count,order,bank;
} FcActorResource;
int fc_read_actor_resource(uint32_t item,FcActorResource *actor);
int fc_reject_actor_resource(uint32_t resource,const char *reason);
uint32_t fc_resolve_actor_references(const FcActorResource *actor);
int fc_load_actor_template(uint32_t resource);
/* A malformed model cancels the visit before dependent actors can load. */
int fc_load_model(uint32_t resource);

#endif
