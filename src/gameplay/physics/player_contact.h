#ifndef FC_PLAYER_CONTACT_H
#define FC_PLAYER_CONTACT_H
#include <stdint.h>

/* Update the model, collider and previous corners together on form change. */
void fc_refresh_player_shape(uint32_t actor,uint32_t blend);
/* Contacts accumulate. Movement consumes the pending push on the next step. */
void fc_queue_contact(uint32_t actor,uint32_t other,uint32_t hits,uint32_t flags);
void fc_sweep_player(uint32_t actor,uint32_t contacts);
#endif
