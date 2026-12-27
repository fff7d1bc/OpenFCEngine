#include "vehicle_pose.h"
#include "floor.h"
#include "gameplay/actors/rewrite_animated_layout.h"
#include "gameplay/ai/native_route_policy.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"

static uint32_t angle(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

/* Upright vehicles use the route's forward direction directly. */
static void upright(uint32_t actor,uint32_t route) {
    uint32_t x=fc_get_u32(route+PC_ROUTE_DIRECTION_X);
    uint32_t z=fc_get_u32(route+PC_ROUTE_DIRECTION_Z);
    uint32_t axes[]={z,0,0u-x, 0,65536,0, x,0,z};
    memcpy(fc_game_pointer(actor+PC_ACTOR_BASIS),axes,sizeof axes);
}

/* Follow one quarter of the change in surface normal per update.
   Off terrain the sampler leaves its output intact, so keep the old up. */
static void follow_surface(uint32_t actor,uint32_t route) {
    uint32_t up[3],normal[3];
    memcpy(up,fc_game_pointer(actor+PC_ACTOR_UP),sizeof up);
    memcpy(normal,up,sizeof normal);
    fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),normal,NULL,NULL);
    for (unsigned i=0;i<3;i++) up[i]=fc_shift_signed(3u*up[i]+normal[i],2);
    fc_orientation(FC_UP_HEADING,up,fc_game_pointer(route+PC_ROUTE_DIRECTION_X),
                   fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
}

void fc_vehicle_pose(uint32_t actor) {
    uint32_t route=actor+PC_ANIMATED_ROUTE;
    uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    if (flags&FC_ROUTE_LOCK_PITCH) {
        if (flags&FC_ROUTE_REFRESH_POSE) {
            uint32_t height=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
            fc_set_u32(actor+PC_ACTOR_Y,height);
        }
        upright(actor,route);
        return;
    }
    if (flags&FC_ROUTE_REFRESH_POSE) {
        follow_surface(actor,route);
        return;
    }

    /* Falling vehicles carry their own pitch and roll. The route
       continues to own yaw and the model frame still sets the center. */
    uint32_t pitch=angle(route+PC_ROUTE_PITCH);
    uint32_t roll=angle(route+PC_ROUTE_BANK_AMOUNT);
    if (flags&0xc0000000u) {
        pitch=fc_get_u32(actor+PC_FALL_PITCH);
        roll=angle(actor+PC_FALL_ROLL);
    }
    void *basis=fc_game_pointer(actor+PC_ACTOR_BASIS);
    fc_rotate_axes(basis,FC_WORLD_ROTATION,angle(route+PC_ROUTE_YAW),pitch,roll,pc_quarter_wave());
    uint32_t frame=angle(actor+PC_ANIMATED_MODEL_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t table=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(basis,fc_game_pointer(pc_contact_boxes(table,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}
