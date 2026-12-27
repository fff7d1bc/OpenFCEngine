/* Cact and Csfx share their effect definitions. An effect's low-byte
   ID selects a slot within the current bank. Aggregates use one table. */
#include "effect_catalogue.h"
#include "game_pool.h"
#include "platform/records.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/floor.h"
#include "rendering/effects/native_cloud.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "math/rewrite_angles.h"

uint32_t fc_effect_control(uint8_t id,uint32_t bank) {
    return PC_FX_MODES+fc_effect_bank_offset(bank,id);
}

void fc_queue_nearby_effect(uint8_t id,uint32_t bank,uint32_t owner,uint32_t overrides) {
    uint32_t request=fc_pool_alloc(PC_FX_REQUEST_BYTES,1);
    if (!request) return;
    fc_set_u8(request+PC_FX_REQUEST_ID,id);
    fc_set_u8(request+PC_FX_REQUEST_FLAGS,0);
    fc_set_u32(request+PC_FX_REQUEST_BANK,bank);
    fc_set_u32(request+PC_FX_REQUEST_OWNER,owner);
    if (owner) fc_set_u32(request+PC_FX_REQUEST_OWNER_ID,fc_get_u32(owner+PC_ACTOR_ID));
    fc_set_u32(request+PC_FX_REQUEST_OVERRIDES,overrides);
    fc_set_u32(request+PC_FX_REQUEST_NEXT,fc_get_u32(PC_FX_PROXIMITY));
    fc_set_u32(PC_FX_PROXIMITY,request);
}

/* Placement uses the forward axis, with floor height measured at the
   original point before applying the three offsets. */
static int place(uint32_t definition,uint8_t id,uint32_t bank) {
    uint32_t placement=fc_pool_alloc(76,2);
    if (!placement) return 0;
    fc_set_u8(placement+73,4);
    uint32_t yaw=(int16_t)fc_get_u16(definition+24);
    uint32_t pitch=(int16_t)fc_get_u16(definition+26);
    uint32_t distance=(int16_t)fc_get_u16(definition+28);
    uint32_t basis[9],point[3];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,0u-pitch,0,pc_quarter_wave());
    memcpy(point,fc_game_pointer(definition+8),sizeof point);
    point[1]=fc_floor_height(point,NULL,NULL,NULL);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(placement+16+4*i,point[i]+fc_cloud_inherit(basis[6+i],distance));
    fc_queue_nearby_effect(id,bank,0,placement);
    return 1;
}

int fc_register_effect(uint32_t definition,unsigned bytes,uint32_t bank) {
    uint8_t id=fc_get_u8(definition+PC_FX_DEF_ID);
    uint32_t slot=PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,id);
    uint32_t previous=fc_get_u32(slot);
    if (fc_get_u8(definition+50)&1) {
        /* Repeated placements share an installed definition. Each still
           creates a request, even if its definition will be reused. */
        if (!place(definition,id,bank)) return 0;
        if (previous && (fc_get_u8(previous+50)&1)) return 1;
    }
    uint32_t copy=fc_pool_alloc(bytes,2);
    if (!copy) return 0;
    memcpy(fc_game_pointer(copy),fc_game_pointer(definition),bytes);
    fc_set_u8(fc_effect_control(id,bank),0);
    if (previous) fc_pool_free(previous);
    if (fc_get_u16(copy+PC_FX_DEF_REPEATS)==1 ||
        (int16_t)fc_get_u16(copy+PC_FX_DEF_PERIOD)<=0) {
        fc_set_u16(copy+PC_FX_DEF_PERIOD,0);
        fc_set_u16(copy+PC_FX_DEF_REPEATS,UINT16_MAX);
    }
    fc_set_u32(slot,copy);
    return 1;
}

int fc_register_aggregate(uint32_t definition) {
    uint32_t slot=PC_FX_AGGREGATES+4*fc_get_u8(definition+20);
    uint32_t previous=fc_get_u32(slot);
    if (previous) fc_pool_free(previous);
    uint32_t group=fc_pool_alloc(28,2);
    fc_set_u32(slot,group);
    if (!group) return 0;
    memcpy(fc_game_pointer(group),fc_game_pointer(definition+24),24);
    fc_set_u16(group+24,fc_get_u16(definition+22));
    fc_set_u8(group+26,fc_get_u8(definition+21));
    return 1;
}
