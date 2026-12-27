#ifndef FC_ACTOR_LIFECYCLE_H
#define FC_ACTOR_LIFECYCLE_H
#include <stdint.h>

/* Actor references point at live records. A creation request holds the
   current handler, resource table, descriptor and optional script table. */
uint32_t fc_allocate_actor(uint32_t bytes);
void fc_append_actor(uint32_t actor);
uint32_t fc_create_actor(uint32_t request);
uint32_t fc_create_ordered_actor(uint32_t request);
int fc_setup_actor(uint32_t record);
void fc_request_actor(uint32_t entry);
void fc_release_actor_order(uint32_t actor);

uint32_t fc_find_actor_by_id(uint32_t identity);
uint32_t fc_find_actor_by_number(uint32_t number);
uint32_t fc_read_actor_attribute(uint32_t number,uint32_t field);
uint32_t fc_query_actor(uint32_t actor,uint32_t field);

void fc_publish_actor_palette(void);
void fc_broadcast_active(uint32_t method,uint32_t argument,uint32_t extra);
void fc_process_active(void);
void fc_notify_nearest(void);
void fc_prepare_contacts(void);

/* Ending can request effects and retirement independently. A retired
   actor loses its identity before the sweep removes it from the roster. */
uint32_t fc_end_actor(uint32_t actor,uint8_t retire,uint8_t emit);
void fc_retire_actor(uint32_t actor);
void fc_clear_actors(void);
void fc_sweep_actors(void);
#endif
