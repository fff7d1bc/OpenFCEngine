#ifndef FC_TEST_PLAYER_MOVEMENT_H
#define FC_TEST_PLAYER_MOVEMENT_H
#include <stdint.h>
#include <stdbool.h>

/* The production player calls these stages locally within each step.
   Tests can drive them separately to inspect the pending response. */
void fc_test_motion_hit(void (*hit)(uint32_t,uint32_t,uint32_t));
uint32_t fc_hover_player(uint32_t actor,uint32_t elapsed,uint32_t steps,uint32_t actions);
uint32_t fc_walk_player(uint32_t actor,uint32_t steps,uint32_t actions);
typedef void (*MoveFn)(uint32_t actor,uint32_t elapsed,uint32_t steps,uint32_t actions,bool hover);
typedef void (*ShapeFn)(uint32_t actor,uint32_t blend);
void fc_trace_motion(MoveFn,ShapeFn);
uint32_t fc_resolve_player_contacts(uint32_t actor);
void fc_refresh_model_center(uint32_t instance);
void fc_update_player_mounts(uint32_t proxy,uint32_t elapsed);
void fc_step_on_surface(uint32_t actor,uint32_t material);

enum {
    FC_WALK_FORWARD=3, FC_WALK_RUN_LAUNCH=13, FC_WALK_HARD_LANDING=18,
    FC_WALK_AIRBORNE=1, FC_WALK_LANDED=2
};
#endif
