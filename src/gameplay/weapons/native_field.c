#include "native_field.h"
#include "gameplay/actors/actor_class.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

uint32_t fc_projectile_number(uint32_t source_number,unsigned source_class) {
    return source_number|(source_class==FC_CLASS_PLAYER_PROXY?0xc000u:0x8000u);
}

uint32_t fc_field_flags(uint32_t flags,uint32_t source) {
    return ((flags|8)&~256u)|(source&256);
}

/* Accelerating shots launch at one eighth of the usual speed. */
uint32_t fc_shot_initial_speed(uint32_t nominal,uint32_t acceleration) {
    return nominal<<(acceleration?1:4);
}

/* The ordinary mine request uses the low five bits of one draw. The
   burst path takes the base lifetime directly. Triggering sets a new timer. */
uint32_t fc_mine_initial_countdown(uint32_t draw,uint32_t lifetime) {
    return lifetime+(uint32_t)((int32_t)((draw&31)*lifetime)/64);
}

uint32_t fc_field_tick(uint32_t speed,uint32_t elapsed) {
    return (uint32_t)((int32_t)(speed*elapsed)/FC_FIELD_HZ);
}

FcSplitFall fc_split_fall(uint32_t vertical,uint32_t gravity,uint32_t elapsed) {
    uint32_t next=vertical-fc_field_tick(gravity,elapsed);
    return (FcSplitFall){next,(int32_t)vertical>=0 && (int32_t)next<0};
}

/* The four lanes choose --, +-, -+, ++ for X and Z respectively.
   The negative interval includes -16384. Zero belongs to the positive one. */
FcSplitSide fc_split_side(enum FcFieldAxis axis,uint32_t lane,uint32_t draw) {
    int positive=lane&(axis==FC_FIELD_X?1:2);
    uint32_t sample=draw&(2*FC_SPLIT_BAND-1);
    uint32_t center=positive?FC_SPLIT_BAND:0u-FC_SPLIT_BAND;
    return (FcSplitSide){sample,center,sample+center-FC_SPLIT_BAND};
}

uint32_t fc_split_drop(uint32_t band,uint32_t draw) {
    return band+(draw&(FC_SPLIT_BAND-1));
}

int fc_field_small(uint32_t speed,uint32_t limit) {
    return (int32_t)fc_magnitude32(speed)<(int32_t)limit;
}

FcMineSensor fc_mine_sensor(int16_t radius) {
    uint32_t r=(uint32_t)radius;
    return (FcMineSensor){2*r,fc_shift_signed(r*r,12)};
}

/* Convert 16.16 position deltas to the radius scale. Each square is
   rounded down independently. A touching pair stays outside. */
FcFieldRange fc_field_range(uint32_t x,uint32_t y,uint32_t z,uint32_t diameter,
                            uint32_t square,uint32_t other) {
    x=fc_shift_signed(x,4);
    y=fc_shift_signed(y,4);
    z=fc_shift_signed(z,4);
    uint32_t xy=fc_shift_signed(x*x,12)+fc_shift_signed(y*y,12);
    uint32_t distance=xy+fc_shift_signed(z*z,12);
    uint32_t limit=square+fc_shift_signed((diameter+other)*other,12);
    return (FcFieldRange){xy,z,distance,limit,(int32_t)distance<(int32_t)limit};
}

FcMineTrigger fc_mine_trigger(uint8_t state) {
    uint8_t launched=(state&~FC_MINE_SETTLED)|FC_MINE_TRIGGERED;
    return (FcMineTrigger){launched,FC_FIELD_HZ,0u-32768,32768};
}

enum FcMineMotion fc_mine_motion(uint8_t state) {
    if (state&FC_MINE_SETTLED) return FC_MINE_WAIT;
    return state&FC_MINE_TRIGGERED?FC_MINE_SPIN:FC_MINE_TRAVEL;
}

/* A falling shell can cross zero directly. A mine with positive
   velocity stops at zero for this update if gravity would overshoot. */
uint32_t fc_mine_fall(uint32_t vertical,uint32_t gravity,uint32_t elapsed) {
    uint32_t drop=fc_field_tick(gravity,elapsed);
    return (int32_t)vertical>0 && (int32_t)drop>(int32_t)vertical?0:vertical-drop;
}

/* Read Y first. A fast component ends the test. Only Y survives the
   floor snap. On a bounce the two horizontal speeds are sampled again. */
FcMineLanding fc_mine_landing(void *mine,FcMineVelocity velocity) {
    uint32_t vertical=velocity(mine,FC_FIELD_Y);
    int settle=fc_field_small(vertical,FC_MINE_SETTLE_LIMIT)
            && fc_field_small(velocity(mine,FC_FIELD_X),FC_MINE_SETTLE_LIMIT)
            && fc_field_small(velocity(mine,FC_FIELD_Z),FC_MINE_SETTLE_LIMIT);
    return (FcMineLanding){vertical,settle};
}

uint32_t fc_field_bounce(uint32_t speed,int vertical) {
    uint32_t product=vertical?0u-5*speed:7*speed;
    return (uint32_t)((int32_t)product/8);
}

FcMineTimer fc_mine_countdown(uint32_t remaining,uint32_t elapsed,uint32_t cutoff) {
    remaining-=elapsed;
    return (FcMineTimer){remaining,(int32_t)remaining<=(int32_t)cutoff};
}
