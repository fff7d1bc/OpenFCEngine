#ifndef FC_NATIVE_LOCOMOTION_H
#define FC_NATIVE_LOCOMOTION_H
#include <stdint.h>
#include <stdbool.h>

/* Sector limits are signed, with a fixed inset and lower-bound priority. */
uint32_t fc_map_inset(uint32_t limit,int upper);
int fc_outside_cell(uint32_t value,uint32_t edge,int upper);
typedef struct {
    uint32_t first, second;
} FcCrossProducts;
FcCrossProducts fc_cross_products(uint32_t ay,uint32_t bz,uint32_t az,uint32_t by);

uint32_t fc_contact_separation(uint32_t dx,uint32_t dz,uint32_t radius,uint32_t other);
uint32_t fc_contact_height(uint32_t dy,uint32_t height);

typedef struct {
    uint32_t intent, event;
} FcMotionCommand;

FcMotionCommand fc_hover_command(uint32_t actions);
uint32_t fc_hover_drag(int16_t idle);
int32_t fc_turn_rate(int16_t accumulated);
unsigned fc_diagonal_direction(uint32_t actions);
uint32_t fc_hover_slope(uint32_t length,uint32_t *excess,uint32_t *square);
int fc_hover_retry(uint32_t y,uint32_t floor,uint32_t retry_floor);

/* Movement state and clip number are different domains. A step can
   advance the former while requesting a new clip in the same update. */
typedef enum {
    FC_WALK_IDLE, FC_WALK_SLOW_FORWARD, FC_WALK_SLOW_BACK,
    FC_WALK_FORWARD, FC_WALK_BACK, FC_WALK_SLOW_LEFT, FC_WALK_SLOW_RIGHT,
    FC_WALK_LEFT, FC_WALK_RIGHT, FC_WALK_USE_JUMP,
    FC_WALK_JUMP_PREPARE, FC_WALK_JUMP_LAUNCH, FC_WALK_JUMP_RISE,
    FC_WALK_RUN_LAUNCH, FC_WALK_RUN_RISE,
    FC_WALK_FAST_PREPARE, FC_WALK_FAST_LAUNCH, FC_WALK_FAST_RISE,
    FC_WALK_HARD_LANDING, FC_WALK_MODE_COUNT
} FcWalkMode;
enum { FC_WALK_AIRBORNE=1, FC_WALK_LANDED=2, FC_WALK_REDUCE_LIFT=8,
       FC_WALK_STEEP=64, FC_WALK_USING=128 };

typedef struct {
    uint8_t clip;                      /* zero leaves clip selection to idle */
    bool brake, lateral;
    uint32_t thrust;                   /* signed 16.16 bits */
    uint8_t advance_to, delay;         /* zero leaves the field untouched */
    uint32_t lift[2];                 /* normal and boosted vertical impulses */
} FcWalkProfile;
typedef struct { bool consume_landing, commit; } FcWalkChange;

FcWalkProfile fc_walk_profile(uint32_t mode,uint32_t inherited_thrust);
FcWalkChange fc_walk_change(uint8_t mode,uint32_t request,uint8_t flags,
                            bool wait_for_landing,uint8_t clip_index);
uint32_t fc_walk_air_lift(uint8_t flags);
uint32_t fc_walk_impact_limit(uint8_t clip_flags);
bool fc_walk_above_floor(uint32_t y,uint32_t floor);

uint32_t fc_walk_request(uint32_t actions);
int fc_walk_jump_probe(uint32_t mode);
int fc_walk_steering(uint32_t mode);
uint32_t fc_walk_turn(uint32_t turn,uint32_t speed);
int fc_walk_stopped(uint32_t largest,int8_t surface);
int fc_walk_fixed_rate(uint32_t mode);
int fc_walk_jump_retry(uint32_t mode);
uint32_t fc_walk_minimum_rate(uint32_t mode);
uint32_t fc_walk_jump_frame(int32_t frame);
#endif
