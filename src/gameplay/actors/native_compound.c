#include "native_compound.h"
#include "math/native_integer.h"
#include "gameplay/combat/native_health.h"

FcActorEnd fc_actor_end(uint32_t flags) {
    if (flags&FC_ACTOR_END_GUARD) return (FcActorEnd){flags,0};
    return (FcActorEnd){flags|FC_ACTOR_END_GUARD|0x10,1};
}

FcKillerLookup fc_killer_lookup(uint32_t tagged) {
    return (FcKillerLookup){tagged&FC_SOURCE_MASK,tagged!=0};
}

/* Quarter the signed default speed, rounding down even for negative values. */
uint32_t fc_patrol_limit(uint16_t value) {
    return (uint32_t)(int16_t)value>>2;
}

int fc_patrol_redirect(uint32_t order) {
    return order==0 || (order>=9 && order<=14);
}

uint32_t fc_patrol_command(uint32_t movement,unsigned command) {
    return (movement&0xf0ffffffu)|(command<<24);
}

uint32_t fc_patrol_cost(int16_t x,int16_t z,int16_t tx,int16_t tz) {
    return (uint32_t)((tx>x?tx-x:x-tx)+(tz>z?tz-z:z-tz));
}

unsigned fc_deployment_clip(unsigned state) {
    return state^(state>>1);
}

int fc_deployment_jitter(unsigned state,uint32_t flags,unsigned delay) {
    return !(flags&32) && (state==2 || delay>1);
}

int fc_deployment_request(unsigned enabled,unsigned state) {
    if (enabled) return state==0 || state==3 ? 1 : 0;
    return state==1 || state==2 ? 3 : 0;
}

/* Divide in sixteenths first. Negative fractions retain the downward
 * rounding of the second, arithmetic shift. */
uint32_t fc_component_rate(int16_t value,int divisor) {
    int scaled=(int)value*16/divisor;
    return (uint32_t)(scaled<0?-((15-scaled)/16):scaled/16);
}

uint32_t fc_component_tint(uint32_t parent,uint32_t child) {
    return (child&~0x2000000u)|(parent&0x2000000u);
}

/* Angles are in 1/4096 of a revolution. At exactly half a turn
 * the positive direction wins. */
FcDeploymentTurn fc_deployment_turn(uint32_t wanted,uint32_t current,uint32_t elapsed) {
    uint32_t delta=(wanted-current)&4095u;
    int backwards=delta>2048;
    uint32_t magnitude=backwards?4096-delta:delta;
    uint32_t step=elapsed*8;
    if ((int32_t)step>(int32_t)magnitude) step=magnitude;
    return (FcDeploymentTurn){0u-backwards,magnitude,backwards?0u-step:step};
}

uint32_t fc_deployment_interval(uint32_t elapsed,unsigned rate) {
    return rate?(uint32_t)((int32_t)(elapsed*rate)/16):elapsed;
}

/* The span is halved before division, even for odd lengths. */
FcDeploymentPosition fc_deployment_position(uint32_t distance,uint32_t span) {
    if ((int32_t)span<=0) return (FcDeploymentPosition){0,65536};
    uint32_t divisor=span>>1;
    uint32_t scale=divisor?0x80000000u/divisor:0x80000000u;
    return (FcDeploymentPosition){scale,fc_fixed_product(scale,distance)};
}

int fc_patrol_can_engage(unsigned mode) {
    return mode==0 || mode==1 || mode==4;
}

int fc_patrol_keeps_action(uint8_t requested,uint8_t attack) {
    return requested==attack || requested==attack+1;
}

int fc_patrol_speed_and_cadence(unsigned mode) {
    return mode!=7 && mode!=8;
}

enum FcPatrolEvent fc_patrol_clip_event(uint32_t pending) {
    /* A higher occupied slot suppresses the event in the low six bits. */
    return pending<=FC_PATROL_END ? (enum FcPatrolEvent)pending : FC_PATROL_NO_EVENT;
}
