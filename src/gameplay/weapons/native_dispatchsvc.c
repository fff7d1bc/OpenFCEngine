#include "native_dispatchsvc.h"

uint32_t fc_action_packet(uint32_t mode) {
    return (mode&128?0x80000u:0)|(mode&512)|(mode&1024?0u:1u);
}

FcShotAlignment fc_action_alignment(uint16_t flags,int32_t dot) {
    if (flags&FC_AIM_STRICT) return (FcShotAlignment){0,dot<62000};
    uint32_t direction=FC_AIM_SIDE;
    if (dot>=60547) direction=FC_AIM_FRONT;
    if (dot<=-60547) direction=FC_AIM_REAR;
    return (FcShotAlignment){direction,(flags&direction)!=0};
}

uint32_t fc_action_forward(uint32_t direction,uint32_t length) {
    uint32_t component=fc_asr32(direction,4);
    return fc_asr32(component*length,8);
}

/* The first pair and the second cosine lose two bits before the planar
   products. Those products wrap at 32 bits. Scaling by radius uses full
   signed products, including the unshifted second sine on the Z axis. */
FcShotScatter fc_action_scatter(uint32_t radius,uint32_t sine,uint32_t cosine,
                                uint32_t second_sine,uint32_t second_cosine) {
    FcShotScatter offset;
    offset.sine=fc_asr32(sine,2);
    offset.cosine=fc_asr32(cosine,2);
    offset.plane=fc_asr32(second_cosine,2);
    uint32_t front=fc_asr32(offset.sine*offset.plane,12);
    offset.side=fc_asr32(offset.cosine*offset.plane,12);
    offset.x=fc_fixed_product(radius,front);
    offset.y=fc_fixed_product(radius,offset.side);
    offset.z=fc_fixed_product(radius,second_sine);
    return offset;
}

/* Clear four low bits of both squared values before comparing them.
   Equal buckets keep the target, even beyond the exact authored length. */
FcShotReach fc_action_reach(uint32_t distance_squared,int16_t length) {
    uint32_t distance=distance_squared&~15u;
    uint32_t limit=fc_asr32((uint32_t)length*(uint32_t)length,8)&~15u;
    return (FcShotReach){distance,limit,(int32_t)distance>(int32_t)limit};
}
