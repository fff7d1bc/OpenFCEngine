/* Class 7 shells and class 15 mines share the same velocity slots.
   Both use 300 Hz gravity and a separate, rounded-down travel factor. */
#include "projectile_motion.h"
#include "native_field.h"
#include "rewrite_field_layout.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/terrain_ray.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/effects/effect_request.h"

static void publish_direction(uint32_t actor) {
    uint32_t speed=fc_vector_length(fc_game_pointer(actor+PC_FIELD_VX));
    fc_set_u32(actor+PC_MOTION_SPEED,fc_field_tick(speed,1));
    FcVector direction={fc_get_u32(actor+PC_FIELD_VX),fc_get_u32(actor+PC_FIELD_VY),
                        fc_get_u32(actor+PC_FIELD_VZ)};
    fc_normalize(&direction,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    fc_set_u32(actor+PC_MOTION_DIRECTION,direction.x);
    fc_set_u32(actor+PC_MOTION_DIRECTION+4,direction.y);
    fc_set_u32(actor+PC_MOTION_DIRECTION+8,direction.z);
}

static void split_children(uint32_t parent) {
    for (unsigned lane=0;lane<FC_SPLIT_ATTEMPTS;lane++) {
        uint32_t child=fc_allocate_actor(PC_SPLIT_BYTES);
        if (!child) continue;

        /* Restore only the allocator's link and identity. Copy forwards. */
        uint32_t identity=fc_get_u32(child+PC_ACTOR_ID);
        uint32_t link=fc_get_u32(child+PC_ACTOR_NEXT);
        for (unsigned k=0;k<PC_SPLIT_BYTES;k+=4)
            fc_set_u32(child+k,fc_get_u32(parent+k));
        fc_set_u32(child+PC_ACTOR_ID,identity);
        fc_set_u32(child+PC_ACTOR_NEXT,link);
        fc_set_u8(child+PC_SPLIT_SUBTYPE,FC_SPLIT_CHILD);
        fc_set_u8(child+PC_ACTOR_CHANNEL_HANDLE,UINT8_MAX);

        /* A failed allocation consumes its lane and no random draws. */
        uint32_t dx=fc_split_side(FC_FIELD_X,lane,fc_random_primary()).delta;
        fc_set_u32(child+PC_FIELD_VX,fc_get_u32(child+PC_FIELD_VX)+dx);
        uint32_t drop=fc_split_drop(lane*FC_SPLIT_BAND,fc_random_primary());
        fc_set_u32(child+PC_FIELD_VY,fc_get_u32(child+PC_FIELD_VY)-drop);
        uint32_t dz=fc_split_side(FC_FIELD_Z,lane,fc_random_primary()).delta;
        fc_set_u32(child+PC_FIELD_VZ,fc_get_u32(child+PC_FIELD_VZ)+dz);
        uint8_t effect=fc_get_u8(parent+PC_SPLIT_EFFECT);
        if (effect) fc_request_effect(child,effect,NULL,1,0);
    }
}

void fc_advance_split(uint32_t shell,uint32_t elapsed) {
    uint32_t source=fc_get_u32(shell+PC_SPLIT_SOURCE);
    if (fc_actor_link(source,shell+PC_SPLIT_SOURCE_ID)==FC_ACTOR_LINK_STALE)
        fc_set_u32(shell+PC_SPLIT_SOURCE,0);
    FcSplitFall fall=fc_split_fall(fc_get_u32(shell+PC_FIELD_VY),
                                   fc_get_u32(shell+PC_SPLIT_GRAVITY),elapsed);
    fc_set_u32(shell+PC_FIELD_VY,fall.vertical);

    uint32_t proposed[3];
    void *position=fc_game_pointer(shell+PC_ACTOR_X);
    fc_step(position,fc_game_pointer(shell+PC_FIELD_VX),elapsed*FC_FIELD_STEP,
            proposed,FC_STEP_COARSE);
    uint32_t blocked=fc_cast_ray(position,proposed,NULL,NULL,1);
    fc_wreckage_shell_trace();
    if (blocked) {
        fc_set_u16(shell+PC_ACTOR_HEALTH,UINT16_MAX);
        fc_set_u8(shell+PC_FIELD_HIT_FLAGS,fc_get_u8(shell+PC_FIELD_HIT_FLAGS)|FC_SPLIT_HIT);
    } else memcpy(position,proposed,sizeof proposed);

    /* A blocked crossing still publishes direction and can split. */
    publish_direction(shell);
    if (fc_get_u8(shell+PC_SPLIT_SUBTYPE)==FC_SPLIT_PARENT && fall.crossed)
        split_children(shell);
}

static void trigger_mine(uint32_t mine) {
    FcMineTrigger trigger=fc_mine_trigger(fc_get_u8(mine+PC_MINE_STATE));
    fc_set_u32(mine+PC_MINE_REMAINING,trigger.remaining);
    fc_set_u8(mine+PC_MINE_STATE,trigger.state);
    fc_set_u16(mine+PC_MINE_RADIUS,0);
    fc_set_u32(mine+PC_FIELD_VX,0);
    fc_set_u32(mine+PC_FIELD_VY,trigger.vertical);
    fc_set_u32(mine+PC_FIELD_VZ,0);
    fc_set_u32(mine+PC_MINE_GRAVITY,trigger.gravity);
    fc_set_u8(mine+PC_MINE_ANGLE,0);
    fc_start_actor_effect(mine);
}

static void scan_mine(uint32_t mine) {
    uint32_t owner=fc_get_u32(mine+PC_MINE_OWNER);
    if (fc_actor_link(owner,mine+PC_MINE_OWNER_ID)==FC_ACTOR_LINK_STALE) {
        fc_set_u32(mine+PC_MINE_OWNER,0);
        owner=0;
    }
    int16_t radius=(int16_t)fc_get_u16(mine+PC_MINE_RADIUS);
    if (!radius) return;

    /* Radius and team survive a trigger for the rest of this scan.
       Effects may change the roster, so recheck its size on every visit. */
    FcMineSensor sensor=fc_mine_sensor(radius);
    uint8_t team=owner?fc_get_u8(owner+PC_ACTOR_TEAM):FC_MINE_NO_TEAM;
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_ACTIVE_COUNT);i++) {
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0 ||
            fc_get_u8(actor+PC_ACTOR_CLASS)==FC_MINE_LINKED_MODEL ||
            fc_get_u8(actor+PC_ACTOR_TEAM)==team ||
            (fc_get_u8(actor+PC_ACTOR_FLAGS)&FC_MINE_SKIP_CONTACT)) continue;
        uint32_t center=actor+PC_ACTOR_BOUND_CENTER;
        uint32_t x=fc_get_u32(center)-fc_get_u32(mine+PC_ACTOR_X);
        uint32_t y=fc_get_u32(center+4)-fc_get_u32(mine+PC_ACTOR_Y);
        uint32_t z=fc_get_u32(center+8)-fc_get_u32(mine+PC_ACTOR_Z);
        if (!fc_field_small(x,FC_MINE_AXIS_LIMIT) ||
            !fc_field_small(y,FC_MINE_AXIS_LIMIT) ||
            !fc_field_small(z,FC_MINE_AXIS_LIMIT)) continue;
        uint32_t other=(uint32_t)(int16_t)fc_get_u16(actor+PC_FIELD_RADIUS);
        if (fc_field_range(x,y,z,sensor.diameter,sensor.square,other).inside)
            trigger_mine(mine);
    }
}

static uint32_t mine_velocity(void *context,enum FcFieldAxis axis) {
    uint32_t mine=*(const uint32_t *)context;
    return fc_get_u32(mine+PC_FIELD_VX+4*axis);
}

static int land_mine(uint32_t mine,uint32_t floor) {
    FcMineLanding landing=fc_mine_landing(&mine,mine_velocity);
    fc_set_u32(mine+PC_ACTOR_Y,floor);
    if (landing.settle) {
        fc_set_u32(mine+PC_FIELD_VX,0);
        fc_set_u32(mine+PC_FIELD_VY,0);
        fc_set_u32(mine+PC_FIELD_VZ,0);
        fc_set_u8(mine+PC_MINE_STATE,fc_get_u8(mine+PC_MINE_STATE)|FC_MINE_SETTLED);
        fc_set_u16(mine+PC_ACTOR_HEALTH,UINT16_MAX);
        return 1;
    }
    if (landing.vertical)
        fc_set_u32(mine+PC_FIELD_VY,fc_field_bounce(landing.vertical,1));
    for (unsigned j=PC_FIELD_VX;j<=PC_FIELD_VZ;j+=8) {
        uint32_t speed=fc_get_u32(mine+j);
        if (speed) fc_set_u32(mine+j,fc_field_bounce(speed,0));
    }
    return 0;
}

static int travel_mine(uint32_t mine,uint32_t elapsed) {
    void *position=fc_game_pointer(mine+PC_ACTOR_X);
    uint32_t floor=fc_floor_height(position,NULL,NULL,NULL)+fc_get_u32(mine+PC_FIELD_CLEARANCE);
    if ((int32_t)fc_get_u32(mine+PC_ACTOR_Y)>(int32_t)floor) {
        uint32_t vertical=fc_mine_fall(fc_get_u32(mine+PC_FIELD_VY),
                                      fc_get_u32(mine+PC_MINE_GRAVITY),elapsed);
        fc_set_u32(mine+PC_FIELD_VY,vertical);
    } else if (land_mine(mine,floor)) return 0;

    uint32_t hit[3];
    void *previous=fc_game_pointer(mine+PC_MINE_PREVIOUS);
    memcpy(previous,position,sizeof hit);
    fc_step(position,fc_game_pointer(mine+PC_FIELD_VX),elapsed*FC_FIELD_STEP,
            position,FC_STEP_COARSE);
    if (!(uint8_t)fc_cast_ray(previous,position,hit,NULL,0)) return 0;
    memcpy(position,hit,sizeof hit);
    fc_set_u16(mine+PC_ACTOR_HEALTH,UINT16_MAX);
    return 1;
}

void fc_advance_mine(uint32_t mine,uint32_t elapsed) {
    scan_mine(mine);
    enum FcMineMotion motion=fc_mine_motion(fc_get_u8(mine+PC_MINE_STATE));
    if (motion!=FC_MINE_WAIT) {
        if (motion==FC_MINE_SPIN) {
            uint8_t angle=fc_get_u8(mine+PC_MINE_ANGLE)+elapsed;
            fc_set_u8(mine+PC_MINE_ANGLE,angle);
            fc_rotate_axes(fc_game_pointer(mine+PC_ACTOR_BASIS),FC_WORLD_ROTATION,
                           (uint32_t)angle<<4,0,0,pc_quarter_wave());
        }
        /* A newly settled mine ages once with zero direction. A direct
           hit skips both the direction update and the countdown. */
        if (travel_mine(mine,elapsed)) return;
        publish_direction(mine);
    }
    FcMineTimer timer=fc_mine_countdown(fc_get_u32(mine+PC_MINE_REMAINING),elapsed,0);
    fc_set_u32(mine+PC_MINE_REMAINING,timer.remaining);
    if (timer.expired) fc_set_u16(mine+PC_ACTOR_HEALTH,UINT16_MAX);
}
