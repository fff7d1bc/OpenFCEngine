#ifndef FC_REWRITE_ADAPTER_H
#define FC_REWRITE_ADAPTER_H
#include <stdint.h>
void fc_guest_sqrt_q16(void);
void fc_guest_reciprocal(void);
void fc_guest_rng_draw_primary(void);
void fc_guest_rng_draw_secondary(void);
void fc_guest_rng_seed_step(void);
void fc_guest_rng_seed_streams(void);
void fc_guest_write_actor_action_mask(void);
void fc_guest_smooth_vector_history(void);
#endif
