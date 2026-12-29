#ifndef FC_MISSION_CATALOGUE_H
#define FC_MISSION_CATALOGUE_H
#include <stdint.h>

void fc_reset_resource_queue(void);
int fc_drain_resources(void);
/* Standalone host checks only. */
void fc_poll_resource_queue(void);
uint32_t fc_take_resource(void);
void fc_reject_resource_queue(void);

int fc_load_sprite_sequence(uint32_t resource);
int fc_load_route_graph(uint32_t resource);
int fc_load_actor_template(uint32_t resource);
/* A malformed model cancels the visit before dependent actors can load. */
int fc_load_model(uint32_t resource);

#endif
