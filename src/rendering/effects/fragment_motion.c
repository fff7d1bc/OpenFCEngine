/* A whole model and a set of loose faces have different lifetime rules.
   Update all geometry before removing expired faces from any owner. */
#include "gameplay/rewrite_session_layout.h"
#include "fragment_internal.h"
#include "effect_request.h"
#include "native_fragment.h"
#include "gameplay/physics/floor.h"
#include "resources/game_pool.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"

static void spin(uint32_t angle,uint32_t rate,uint32_t delta) {
    uint32_t step=fc_piece_rate((int16_t)fc_get_u16(rate),delta);
    fc_set_u16(angle,fc_get_u16(angle)+step);
}

static void update_model(uint32_t owner,uint32_t delta) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t model=link && (fc_get_u8(link+PC_FX_LINK_FLAGS)&2)?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    if (!model) {
        fc_finish_fragment_owner(owner);
        return;
    }
    uint32_t state=fc_get_u32(owner+FRAGMENT_MODEL_STATE),rotation[9];
    fc_rotate_axes(rotation,FC_WORLD_ROTATION,(int16_t)fc_get_u16(state+4),
                   (int16_t)fc_get_u16(state+6),0,pc_quarter_wave());
    fc_transform_points(rotation,fc_game_pointer(owner+PC_FX_POSE),fc_game_pointer(model+4),3);
    uint32_t acceleration[3]={0,fc_get_u32(state),0};
    uint32_t *velocity=fc_game_pointer(state+12),*position=fc_game_pointer(model+40);
    fc_step(velocity,acceleration,218*delta,velocity,FC_STEP_COARSE);
    fc_step(position,velocity,218*delta,position,FC_STEP_COARSE);
    spin(state+4,state+8,delta);
    spin(state+6,state+10,delta);
    uint32_t floor=fc_floor_height(position,NULL,NULL,NULL);
    state=fc_get_u32(owner+FRAGMENT_MODEL_STATE);
    if ((int32_t)fc_get_u32(model+44)<=(int32_t)floor) fc_set_u16(state+24,UINT16_MAX);
    else {
        /* Exact zero survives for attached models. */
        int16_t time=(int16_t)fc_get_u16(state+24);
        if (time>0) fc_set_u16(state+24,time-delta);
    }
}

static void update_faces(uint32_t owner,uint32_t delta) {
    uint32_t part=fc_get_u32(owner+FRAGMENT_HEAD);
    if (!part) {
        fc_finish_fragment_owner(owner);
        return;
    }
    uint32_t step=218*delta,phase=fc_get_u32(PC_FRAME_SERIAL);
    for (unsigned i=0;part;i++,part=fc_get_u32(part+PART_NEXT)) {
        uint32_t gravity=fc_piece_velocity(fc_get_u32(part+PART_GRAVITY),step);
        fc_set_u32(part+PART_VELOCITY+4,fc_get_u32(part+PART_VELOCITY+4)+gravity);
        uint32_t *position=fc_game_pointer(fc_fragment_position(part));
        fc_step(position,fc_game_pointer(part+PART_VELOCITY),step,position,FC_STEP_COARSE);
        spin(part+PART_YAW,part+PART_YAW_RATE,delta);
        spin(part+PART_PITCH,part+PART_PITCH_RATE,delta);
        if (!((phase^i)&7)) {
            uint32_t floor=fc_floor_height(position,NULL,NULL,NULL);
            if ((int32_t)position[1]<=(int32_t)floor) fc_set_u16(part+PART_LIFETIME,UINT16_MAX);
        }
        int16_t time=(int16_t)fc_get_u16(part+PART_LIFETIME);
        if (time>0) {
            time=(int16_t)(time-delta);
            fc_set_u16(part+PART_LIFETIME,time>0?time:-1);
        }
    }
}

void fc_update_fragments(uint32_t first,uint32_t delta) {
    for (uint32_t owner=first;owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        if (fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER) continue;
        uint8_t flags=fc_get_u8(owner+FRAGMENT_FLAGS);
        if (flags&FC_FRAGMENT_MODEL) update_model(owner,delta);
        else if (!(flags&FC_FRAGMENT_BREAKUP)) update_faces(owner,delta);
    }
}

/* Geometry remains readable after unlinking until the next allocation. */
static uint32_t recycle(uint32_t owner,uint32_t previous,uint32_t part) {
    fc_set_u32(FRAGMENT_COUNT,fc_get_u32(FRAGMENT_COUNT)-1);
    fc_set_u32(previous?previous+PART_NEXT:owner+FRAGMENT_HEAD,fc_get_u32(part+PART_NEXT));
    fc_set_u32(part+PART_NEXT,fc_get_u32(FRAGMENT_FREE));
    fc_set_u32(FRAGMENT_FREE,part);
    if (fc_get_u8(part+PART_KIND)&FC_FRAGMENT_ATTACHED) {
        uint32_t count=fc_get_u32(part+PART_LINK)+PC_FX_LINK_COUNT;
        fc_set_u16(count,fc_get_u16(count)-1);
        uint32_t flags=fc_get_u32(part+PART_LINK)+PC_FX_LINK_FLAGS;
        fc_set_u8(flags,fc_get_u8(flags)|1);
    }
    return fc_get_u32(owner+FRAGMENT_HEAD);
}

void fc_free_fragment_owner(uint32_t owner) {
    if (fc_get_u8(owner+FRAGMENT_FLAGS)&FC_FRAGMENT_MODEL)
        fc_pool_free(fc_get_u32(owner+FRAGMENT_MODEL_STATE));
    uint32_t part=fc_get_u32(owner+FRAGMENT_HEAD);
    while (part) {
        uint32_t next=fc_get_u32(part+PART_NEXT);
        if (!recycle(owner,0,part)) break;
        part=next;
    }
    fc_pool_free(owner);
}

static unsigned bank(uint32_t owner) {
    return (fc_get_u8(owner+PC_FX_MODE)>>1)&1;
}

static void expire_model(uint32_t owner) {
    uint32_t state=fc_get_u32(owner+FRAGMENT_MODEL_STATE);
    if ((int16_t)fc_get_u16(state+24)>=0) return;
    uint32_t code=fc_get_u8(owner+FRAGMENT_SUCCESSOR);
    fc_finish_fragment_owner(owner);
    if (!code) return;
    uint32_t direction[3];
    memcpy(direction,fc_game_pointer(state+12),sizeof direction);
    uint16_t speed=fc_shift_signed(fc_guidance(direction),12);
    if ((int32_t)direction[1]<0) direction[1]=0u-direction[1];
    uint8_t placement[76]={0};
    memcpy(placement+4,direction,sizeof direction);
    memcpy(placement+64,&speed,sizeof speed);
    placement[73]=2;
    /* The low byte selects the successor. Retain the upper bits of
       upward velocity passed with it to effect dispatch. */
    code|=direction[1]&~255u;
    fc_spawn_effect(fc_get_u32(owner+PC_FX_ATTACHMENT),0,code,placement,bank(owner));
}

static void face_successor(uint32_t owner,uint32_t part) {
    if ((fc_get_u32(FRAGMENT_COUNT)&3)<=1) return;
    uint8_t code=fc_get_u8(owner+FRAGMENT_SUCCESSOR);
    if (!code) return;
    int attached=fc_get_u8(part+PART_KIND)&FC_FRAGMENT_ATTACHED;
    uint32_t radius=attached?fc_get_u32(part+PART_LINK)+FRAGMENT_LINK_RADIUS:part+PART_RADIUS;
    uint32_t scale=(uint32_t)(int16_t)fc_get_u16(radius)<<4;
    uint8_t placement[76]={0};
    memcpy(placement,&scale,sizeof scale);
    memcpy(placement+16,fc_game_pointer(fc_fragment_position(part)),12);
    placement[73]=5;
    fc_request_effect(0,code,placement,bank(owner),0);
}

static void remove_faces(uint32_t owner) {
    uint32_t previous=0,part=fc_get_u32(owner+FRAGMENT_HEAD);
    while (part) {
        uint32_t next=fc_get_u32(part+PART_NEXT);
        if ((int16_t)fc_get_u16(part+PART_LIFETIME)>=0) previous=part;
        else {
            if (!recycle(owner,previous,part)) fc_finish_fragment_owner(owner);
            face_successor(owner,part);
        }
        part=next;
    }
}

void fc_remove_fragments(uint32_t first) {
    for (uint32_t owner=first;owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        uint8_t flags=fc_get_u8(owner+FRAGMENT_FLAGS);
        if (flags&FC_FRAGMENT_MODEL) expire_model(owner);
        else if (!(flags&FC_FRAGMENT_BREAKUP)) remove_faces(owner);
    }
}
